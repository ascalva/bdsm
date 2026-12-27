#pragma once
// -- Tests / made tables: mode tables of boards that a test knows completely --------------------------------
// OBJECT:    a mode table written in memory (MadeTable), and a board given by its modes, all of them, from
//            which such a table is made (Known).
// INVARIANT: the bytes are mode_table.hpp's layout; a Known board's table has the modes below complete_to_hz
//            and the give at rest of all of them, as tools/bdsmtools/fem/board_table.py writes a computed
//            one.
// ENFORCED:  test: every table made here is opened by ModeTable::open, which takes no other layout
//            (test_full_board.cpp, test_treble_gate.cpp).
// SEE:       bdsm/tables/mode_table.hpp (the layout); bdsm/assemblies/full_board.hpp (the arrays a board
// needs);
//            test_mode_table.cpp (the reader, on a file from the Python writer).
//
// Why. A computed table has 9,000 modes that nobody knows from anywhere else. A test wants a board of which
// it knows the truth: some hundreds of modes up to a frequency far above the engine's reach, made up at
// random. The table then gets the lower ones, and of the others only what they add to the give at rest,
//
//   C = sum over ALL modes of w w^T / (m omega^2),
//
// and the test compares what the engine makes of the table with the whole board.

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#include "test_util.hpp"

namespace bdsmtest {

/// A mode table laid out from arrays in memory: mode_table.hpp's layout, written.
class MadeTable {
 public:
  /// An array of numbers, rows x cols (cols 1: a vector), in the place of one of that name if there is one.
  void numbers(const std::string& name, std::size_t rows, std::size_t cols, const std::vector<double>& x) {
    std::vector<std::byte> raw(x.size() * sizeof(double));
    if (!x.empty()) std::memcpy(raw.data(), x.data(), raw.size());
    put({name, 1, rows, cols, raw});
  }
  /// An array of bytes, rows x cols, or a vector of them.
  void bytes(const std::string& name, std::size_t rows, std::size_t cols,
             const std::vector<std::uint8_t>& x) {
    std::vector<std::byte> raw(x.size());
    for (std::size_t i = 0; i < x.size(); ++i) raw[i] = std::byte{x[i]};
    put({name, 2, rows, cols, raw});
  }
  void bytes(const std::string& name, const std::vector<std::uint8_t>& x) { bytes(name, x.size(), 1, x); }
  /// The array of that name without its last row.
  void shorten(const std::string& name) {
    for (Array& a : arrays_)
      if (a.name == name) a.raw.resize(a.raw.size() / a.rows * (a.rows - 1)), --a.rows;
  }
  /// The array of that name with another number in its last place.
  void spoil(const std::string& name, double x) {
    for (Array& a : arrays_)
      if (a.name == name) std::memcpy(a.raw.data() + a.raw.size() - sizeof x, &x, sizeof x);
  }
  /// The table without the array of that name.
  void drop(const std::string& name) {
    std::erase_if(arrays_, [&](const Array& a) { return a.name == name; });
  }
  /// The file.
  [[nodiscard]] std::vector<std::byte> file() const {
    std::vector<std::byte> out(32 + 96 * arrays_.size());
    const auto set = [&](std::size_t at, auto value) { std::memcpy(out.data() + at, &value, sizeof(value)); };
    std::memcpy(out.data(), "BDSMTAB", 8);
    set(8, std::uint32_t{1});
    set(12, static_cast<std::uint32_t>(arrays_.size()));
    for (std::size_t a = 0; a < arrays_.size(); ++a) {
      const Array& x = arrays_[a];
      out.resize((out.size() + 63) / 64 * 64);
      const std::size_t at = 32 + 96 * a;
      std::memcpy(out.data() + at, x.name.data(), x.name.size());
      set(at + 48, x.type);
      set(at + 52, std::uint32_t{2});
      set(at + 56, std::uint64_t{x.rows});
      set(at + 64, std::uint64_t{x.cols});
      set(at + 72, std::uint64_t{out.size()});
      out.insert(out.end(), x.raw.begin(), x.raw.end());
    }
    set(16, std::uint64_t{out.size()});
    return out;
  }

 private:
  struct Array {
    std::string name;
    std::uint32_t type;
    std::size_t rows, cols;
    std::vector<std::byte> raw;
  };
  void put(Array a) {
    drop(a.name);
    arrays_.push_back(std::move(a));
  }
  std::vector<Array> arrays_;
};

/// A board that a test knows completely: its modes up to wherever it likes, their weights at every port and
/// microphone, and the keys its strings belong to. A mode answers a push at the complex frequency s with
/// w w^T / (m (s^2 + 2 sigma s + omega^2)): omega = 2 pi freq_hz is its frequency without its loss.
struct Known {
  std::vector<double> freq_hz, decay_per_s, mass_kg;
  std::vector<std::vector<double>> weight;                    ///< [ports][modes]
  std::vector<std::vector<double>> mic_accel, mic_vel;        ///< [mics][modes]
  std::vector<std::uint8_t> note = {21, 40, 40, 60, 60, 60};  ///< one key with one string, two, three
  std::vector<std::uint8_t> unison = {0, 0, 1, 0, 1, 2};
  double complete_to_hz = 21600.0;
  std::vector<double> beyond;  ///< [ports][ports]: the give at rest [m/N] of modes not listed; empty: none

  [[nodiscard]] std::size_t strings() const { return note.size(); }
  [[nodiscard]] std::size_t ports() const { return 2 * note.size(); }
  /// A mode's stiffness at rest [N/m].
  [[nodiscard]] double stiffness(std::size_t n) const {
    const double w = 2.0 * kPi * freq_hz[n];
    return mass_kg[n] * w * w;
  }
  /// The give at rest of the whole board [m/N], ports x ports.
  [[nodiscard]] std::vector<double> compliance() const {
    const std::size_t p = ports();
    std::vector<double> c(p * p);
    for (std::size_t a = 0; a < p; ++a)
      for (std::size_t b = 0; b <= a; ++b) {
        for (std::size_t n = 0; n < freq_hz.size(); ++n)
          c[a * p + b] += weight[a][n] * weight[b][n] / stiffness(n);
        if (!beyond.empty()) c[a * p + b] += beyond[a * p + b];
        c[b * p + a] = c[a * p + b];
      }
    return c;
  }
  /// Its table: the modes below complete_to_hz, sorted already, and everything else FullBoard reads.
  [[nodiscard]] MadeTable table() const {
    std::size_t n = 0;
    while (n < freq_hz.size() && freq_hz[n] < complete_to_hz) ++n;
    const auto head = [n](const std::vector<double>& x) {
      return std::vector<double>(x.begin(), x.begin() + static_cast<std::ptrdiff_t>(n));
    };
    const auto rows = [&](const std::vector<std::vector<double>>& x) {
      std::vector<double> out;
      for (const std::vector<double>& r : x)
        out.insert(out.end(), r.begin(), r.begin() + static_cast<std::ptrdiff_t>(n));
      return out;
    };
    MadeTable t;
    t.numbers("mode.complete_to_hz", 1, 1, {complete_to_hz});
    t.numbers("mode.freq_hz", n, 1, head(freq_hz));
    t.numbers("mode.decay_per_s", n, 1, head(decay_per_s));
    t.numbers("mode.mass_kg", n, 1, head(mass_kg));
    t.bytes("mode.role", std::vector<std::uint8_t>(n, 0));
    t.bytes("string.note", note);
    t.bytes("string.unison", unison);
    t.numbers("port.weight", ports(), n, rows(weight));
    t.numbers("port.compliance", ports(), ports(), compliance());
    t.numbers("mic.acceleration", mic_accel.size(), n, rows(mic_accel));
    t.numbers("mic.velocity", mic_vel.size(), n, rows(mic_vel));
    std::vector<double> at;  // the first microphone 2 m up, the next ones a metre further along x each
    for (std::size_t j = 0; j < mic_accel.size(); ++j)
      for (const double x : {static_cast<double>(j), 0.25, 2.0}) at.push_back(x);
    t.numbers("mic.place_m", mic_accel.size(), 3, at);
    return t;
  }
};

}  // namespace bdsmtest
