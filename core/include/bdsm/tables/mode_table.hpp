#pragma once
// -- Tables / mode table: a computed body's modes, read from a .bdsmt file ----------------------------------
// OBJECT:    a view of one mode table that lies in memory: which arrays it has, where each lies, and their
//            numbers one at a time.
// INVARIANT: open() accepts only a whole file of this layout, every array of a known kind and inside it, so
//            that no later read leaves it; the table is never changed, copied or kept: the caller's bytes
//            must outlive the view, and stay as they are.
// ENFORCED:  test: test_mode_table.cpp (a table that the Python writer made, read back number for number, and
//            the same table cut short, and damaged in every field that a read depends on).
// SEE:       tools/bdsmtools/fem/mode_table.py (the writer, and the same layout); docs/DESIGN.md, "Offline
//            Python toolchain and data formats"; assemblies/full_board.hpp (which builds a soundboard from
//            one).
//
// Some bodies take minutes to compute, a soundboard with its bridges for one. That is done once, by the
// Python tools, and the result is a file of named arrays in SI units that knows nothing of sample rates. What
// depends on the rate the engine works out itself, when it is set up. Who reads the file into memory is the
// caller's matter (the core opens no files): a Python binding, a plug-in, a test.
//
// The layout. All integers are unsigned and little-endian.
//
//   offset  bytes    what
//   0       8        "BDSMTAB" and a zero byte
//   8       4        the version of this layout, 1
//   12      4        A, how many arrays there are
//   16      8        the length of the whole file in bytes
//   24      8        zero
//   32      96 x A   the directory, one entry for each array:
//                      48   its name in ASCII, filled up with zero bytes
//                       4   its type: 1 float64, 2 bytes
//                       4   how many dimensions it has, 1 or 2
//                      16   its two dimensions, 8 bytes each (the second is 1 for a vector)
//                       8   where its numbers begin, from the start of the file
//                      16   zero
//   ...              the numbers, row by row, each array at a multiple of 64 bytes
//
// Why the numbers are read by copying their bytes (std::memcpy). The file is bytes, and C++ allows no pointer
// to double into bytes that no double was written to. A copy of eight bytes is one load on every machine the
// engine runs on, and it also works where the caller's memory is not aligned.
//
// What cannot lead a read astray is not looked for here: bytes that should be zero and are not, arrays that
// share bytes, two arrays of one name (find() takes the first; mode_table.py's reader refuses such a file).
//
// Plan time only: nothing here is for the audio thread, and nothing allocates.

#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
#include <string_view>

#include "bdsm/config.hpp"

namespace bdsm {

/// One array of a mode table: where it lies and how to read it. Valid as long as the table's bytes are.
struct TableArray {
  const std::byte* first = nullptr;  ///< its first number; null: no such array
  std::size_t rows = 0;              ///< the first dimension
  std::size_t cols = 0;              ///< the second; 1 for a vector
  bool numbers = false;              ///< float64; else bytes

  /// How many entries it has in all.
  [[nodiscard]] std::size_t size() const noexcept { return rows * cols; }
  /// Whether it is an array of r x c numbers.
  [[nodiscard]] bool is(std::size_t r, std::size_t c) const noexcept {
    return first != nullptr && numbers && rows == r && cols == c;
  }
  /// Whether it is an array of n bytes.
  [[nodiscard]] bool is_bytes(std::size_t n) const noexcept {
    return first != nullptr && !numbers && rows == n && cols == 1;
  }
  /// Row i, column j of an array of numbers (i < rows, j < cols, unchecked).
  [[nodiscard]] double number(std::size_t i, std::size_t j = 0) const noexcept {
    double x;
    std::memcpy(&x, first + (i * cols + j) * sizeof(double), sizeof(double));
    return x;
  }
  /// Whether every number is finite and no larger than `most`, up or down. True for bytes, and where there is
  /// no array.
  [[nodiscard]] bool within(double most) const noexcept {
    for (std::size_t i = 0; numbers && i < rows; ++i)
      for (std::size_t j = 0; j < cols; ++j)
        if (!(std::abs(number(i, j)) <= most)) return false;  // so written that no number fails too
    return true;
  }
  /// Entry i of an array of bytes (i < rows, unchecked).
  [[nodiscard]] std::uint8_t byte(std::size_t i) const noexcept {
    return std::to_integer<std::uint8_t>(first[i]);
  }
};

/// A mode table in the caller's memory. A value: copy it freely, as long as the bytes stay.
class ModeTable {
 public:
  static constexpr std::uint32_t kVersion = 1;  ///< the version of the layout that this reads

  /// View the file whose bytes are given. invalid_argument, and an empty table, unless it is a mode table of
  /// this version, whole, with every array inside it. What the arrays mean is for their reader to check.
  Status open(std::span<const std::byte> file) noexcept {
    static_assert(std::endian::native == std::endian::little, "the file's numbers are little-endian");
    *this = ModeTable{};
    if (file.size() < kHead || std::memcmp(file.data(), "BDSMTAB", 8) != 0) return Status::invalid_argument;
    const auto count = get<std::uint32_t>(file, 12);
    if (get<std::uint32_t>(file, 8) != kVersion || get<std::uint64_t>(file, 16) != file.size() ||
        (file.size() - kHead) / kEntry < count)
      return Status::invalid_argument;
    for (std::uint32_t a = 0; a < count; ++a)
      if (!entry_ok(file, a)) return Status::invalid_argument;
    file_ = file;
    count_ = count;
    return Status::ok;
  }

  /// The array of that name, or one whose first is null. A look through the directory, a few dozen names.
  [[nodiscard]] TableArray find(std::string_view name) const noexcept {
    TableArray out;
    if (name.empty() || name.size() >= kName) return out;
    for (std::uint32_t a = 0; a < count_; ++a) {
      const std::byte* at = file_.data() + kHead + a * kEntry;
      if (std::memcmp(at, name.data(), name.size()) != 0 || at[name.size()] != std::byte{0}) continue;
      const Entry e = entry(file_, a);
      out.first = file_.data() + e.start;
      out.rows = static_cast<std::size_t>(e.rows);
      out.cols = static_cast<std::size_t>(e.cols);
      out.numbers = e.type == kNumbers;
      return out;
    }
    return out;
  }

  /// How many arrays it has; 0 before open().
  [[nodiscard]] int arrays() const noexcept { return static_cast<int>(count_); }

 private:
  static constexpr std::size_t kHead = 32;       ///< bytes before the directory
  static constexpr std::size_t kEntry = 96;      ///< bytes of a directory entry
  static constexpr std::size_t kName = 48;       ///< bytes of a name, its last a zero
  static constexpr std::uint32_t kNumbers = 1;   ///< an entry's type: float64
  static constexpr std::uint32_t kBytes = 2;     ///< an entry's type: bytes
  static constexpr std::size_t kAlignment = 64;  ///< every array starts at a multiple of it

  /// A directory entry's numbers.
  struct Entry {
    std::uint32_t type = 0, dimensions = 0;
    std::uint64_t rows = 0, cols = 0, start = 0;
  };

  /// The number of type U at the offset at of the file (at + sizeof(U) within it, unchecked).
  template <class U>
  static U get(std::span<const std::byte> file, std::size_t at) noexcept {
    U x;
    std::memcpy(&x, file.data() + at, sizeof(U));
    return x;
  }
  /// Entry a of the directory, which lies inside the file (unchecked).
  static Entry entry(std::span<const std::byte> file, std::uint32_t a) noexcept {
    const std::size_t at = kHead + a * kEntry + kName;
    return {get<std::uint32_t>(file, at), get<std::uint32_t>(file, at + 4), get<std::uint64_t>(file, at + 8),
            get<std::uint64_t>(file, at + 16), get<std::uint64_t>(file, at + 24)};
  }
  /// Whether entry a is one that this version knows, with a name that ends, and its numbers inside the file.
  static bool entry_ok(std::span<const std::byte> file, std::uint32_t a) noexcept {
    const Entry e = entry(file, a);
    if (e.type != kNumbers && e.type != kBytes) return false;
    if (e.dimensions != 2 && !(e.dimensions == 1 && e.cols == 1)) return false;
    const std::byte* name = file.data() + kHead + a * kEntry;
    if (name[0] == std::byte{0} || name[kName - 1] != std::byte{0}) return false;
    if (e.start % kAlignment != 0 || e.start > file.size()) return false;
    // Room for rows x cols entries, asked by division, so that no product can overflow.
    const std::uint64_t room = (file.size() - e.start) / (e.type == kNumbers ? sizeof(double) : 1);
    return e.rows == 0 || e.cols == 0 || e.rows <= room / e.cols;
  }

  std::span<const std::byte> file_;  ///< the caller's bytes; empty before open()
  std::uint32_t count_ = 0;          ///< the arrays
};

}  // namespace bdsm
