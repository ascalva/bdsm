// -- Tests / mode table: the .bdsmt reader, on a table from the Python writer and on damaged ones -----------
// OBJECT:    the tests of bdsm/tables/mode_table.hpp: opening a file's bytes, finding its arrays, reading
// them. INVARIANT: numbers are compared bit for bit with those the writer was given; no file opens that is
// damaged
//            where a read depends on it.
// ENFORCED:  by construction (each case names its damage). The sample itself is kept true by
//            tests/python/test_mode_table.py's test_the_c_plus_plus_tests_sample_is_the_writers.
// SEE:       bdsm/tables/mode_table.hpp (the layout, byte by byte); tools/bdsmtools/fem/mode_table.py (the
//            writer).
//
// Why it matters. The writer is Python and the reader C++. Each has the layout written down for itself, so
// each could be wrong in its own way and still agree with its own tests. The sample, tests/cpp/data/
// mode_table_sample.bdsmt, was written by the one and is read by the other.
//
// It holds three arrays: four numbers that are easily damaged (a negative zero, the smallest and the largest
// double, and a third), a matrix of three rows and four columns whose entries are 0/7 to 11/7, and three
// bytes.

#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iterator>
#include <limits>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/tables/mode_table.hpp"

#include "made_table.hpp"

namespace {

/// The sample's bytes, from the file.
std::vector<std::byte> sample() {
  std::ifstream in(std::string(BDSM_TEST_DATA) + "/mode_table_sample.bdsmt", std::ios::binary);
  const std::vector<char> raw((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  std::vector<std::byte> out(raw.size());
  if (!raw.empty()) std::memcpy(out.data(), raw.data(), raw.size());
  return out;
}

/// Whether a and b are the same double, bit for bit: a -0 is not a 0.
bool same(double a, double b) { return std::bit_cast<std::uint64_t>(a) == std::bit_cast<std::uint64_t>(b); }

/// The file with the value x written over its bytes from at on, all of which it must have.
template <class U>
std::vector<std::byte> changed(std::vector<std::byte> file, std::size_t at, U x) {
  REQUIRE(file.size() >= at + sizeof(U));
  std::memcpy(file.data() + at, &x, sizeof(U));
  return file;
}

/// Whether the bytes open as a mode table.
bool opens(std::span<const std::byte> file) {
  bdsm::ModeTable t;
  const bool ok = t.open(file) == bdsm::Status::ok;
  if (!ok) CHECK((t.arrays() == 0 && t.find("mode.freq_hz").first == nullptr));  // and leaves nothing
  return ok;
}

}  // namespace

// Every number that the Python writer was given comes back with its own bits, in its own row and column, from
// bytes that lie at an odd address too: the reader copies, so it needs no alignment.
TEST_CASE("mode table: the Python writer's table is read back number for number") {
  const std::vector<std::byte> file = sample();
  REQUIRE(!file.empty());
  std::vector<std::byte> shifted(file.size() + 1);
  std::memcpy(shifted.data() + 1, file.data(), file.size());
  for (const std::span<const std::byte> bytes :
       {std::span<const std::byte>(file), std::span<const std::byte>(shifted).subspan(1)}) {
    bdsm::ModeTable t;
    REQUIRE(t.open(bytes) == bdsm::Status::ok);
    CHECK(t.arrays() == 3);

    const bdsm::TableArray f = t.find("mode.freq_hz");
    REQUIRE(f.is(4, 1));
    CHECK(same(f.number(0), -0.0));
    CHECK(same(f.number(1), std::numeric_limits<double>::denorm_min()));
    CHECK(same(f.number(2), std::numeric_limits<double>::max()));
    CHECK(same(f.number(3), 1.0 / 3.0));

    const bdsm::TableArray w = t.find("port.weight");
    REQUIRE(w.is(3, 4));
    for (std::size_t i = 0; i < 3; ++i)
      for (std::size_t j = 0; j < 4; ++j) CHECK(same(w.number(i, j), static_cast<double>(4 * i + j) / 7.0));

    const bdsm::TableArray r = t.find("mode.role");
    REQUIRE(r.is_bytes(3));
    CHECK((r.byte(0) == 0 && r.byte(1) == 1 && r.byte(2) == 255));
    CHECK_FALSE(r.is(3, 1));  // bytes are not numbers
  }
}

// A name must match as a whole: neither its beginning nor a longer one finds an array.
TEST_CASE("mode table: names match whole or not at all") {
  const std::vector<std::byte> file = sample();
  bdsm::ModeTable t;
  CHECK(t.find("mode.freq_hz").first == nullptr);  // before open()
  REQUIRE(t.open(file) == bdsm::Status::ok);
  for (const std::string_view name : {"", "mode", "mode.freq_h", "mode.freq_hz ", "Mode.freq_hz"})
    CHECK(t.find(name).first == nullptr);
  CHECK(t.find(std::string(60, 'x')).first == nullptr);
}

// Four numbers, the largest of them -3; the same with one that is none or without end; bytes, and an array
// that is not there, which have no numbers to be too large.
TEST_CASE("mode table: numbers within a limit") {
  bdsmtest::MadeTable made;
  const auto within = [&](const char* name, double most) {
    const std::vector<std::byte> file = made.file();
    bdsm::ModeTable t;
    REQUIRE(t.open(file) == bdsm::Status::ok);
    return t.find(name).within(most);
  };
  made.numbers("four", 2, 2, {1.0, -3.0, 0.0, 2.0});
  made.bytes("bytes", {7, 8});
  CHECK(within("four", 3.0));
  CHECK_FALSE(within("four", 2.9));
  CHECK((within("bytes", 0.0) && within("none", 0.0)));
  using Limits = std::numeric_limits<double>;
  for (const double x : {Limits::quiet_NaN(), Limits::infinity(), -Limits::infinity()}) {
    made.spoil("four", x);
    CHECK_FALSE(within("four", 1e300));
  }
}

// The sample cut at every length, longer by one byte, and with one field after the other wrong: another magic
// or version, a wrong length, a directory larger than the file, an unknown type, a wrong count of dimensions,
// numbers beyond the end or at no multiple of 64, a product of dimensions that overflows, a name that is
// empty or never ends.
TEST_CASE("mode table: a damaged file does not open") {
  const std::vector<std::byte> file = sample();
  REQUIRE(opens(file));
  for (std::size_t n = 0; n < file.size(); ++n) CHECK_FALSE(opens(std::span(file).first(n)));
  std::vector<std::byte> longer = file;
  longer.push_back(std::byte{0});
  CHECK_FALSE(opens(longer));

  CHECK_FALSE(opens(changed(file, 0, 'X')));
  CHECK_FALSE(opens(changed(file, 8, std::uint32_t{2})));
  CHECK_FALSE(opens(changed(file, 16, std::uint64_t{file.size() - 1})));
  CHECK_FALSE(opens(changed(file, 12, std::uint32_t{1} << 31U)));
  constexpr std::size_t entry = 32 + 96;  // the matrix's
  CHECK_FALSE(opens(changed(file, entry, char{0})));
  CHECK_FALSE(opens(changed(file, entry + 47, 'x')));
  CHECK_FALSE(opens(changed(file, entry + 48, std::uint32_t{3})));
  CHECK_FALSE(opens(changed(file, entry + 52, std::uint32_t{3})));
  CHECK_FALSE(opens(changed(file, entry + 52, std::uint32_t{1})));  // a vector of four columns
  CHECK_FALSE(opens(changed(file, entry + 56, std::uint64_t{1} << 62U)));
  CHECK_FALSE(opens(changed(file, entry + 64, std::uint64_t{1} << 62U)));
  CHECK_FALSE(opens(changed(file, entry + 72, std::uint64_t{file.size()})));
  CHECK_FALSE(opens(changed(file, entry + 72, std::uint64_t{1} << 63U)));
  CHECK_FALSE(opens(changed(file, entry + 72, std::uint64_t{33})));
}

// A directory that goes on past the file's end is refused for that, before anything there is read: here the
// memory behind the file holds an entry that would pass.
TEST_CASE("mode table: a directory longer than its file is not read") {
  const std::vector<std::byte> file = sample();
  constexpr std::size_t head = 32, entry = 96;
  // A file of two entries, both the sample's first, but of no rows, which could stand anywhere.
  std::vector<std::byte> two(file.begin(), file.begin() + head);
  for (int i = 0; i < 2; ++i) two.insert(two.end(), file.begin() + head, file.begin() + head + entry);
  for (std::size_t i = 0; i < 2; ++i) {
    two = changed(two, head + i * entry + 56, std::uint64_t{0});
    two = changed(two, head + i * entry + 72, std::uint64_t{0});
  }
  two = changed(two, 12, std::uint32_t{2});
  REQUIRE(opens(changed(two, 16, std::uint64_t{two.size()})));
  // The same bytes as a file that ends after the first entry.
  two = changed(two, 16, std::uint64_t{head + entry});
  CHECK_FALSE(opens(std::span(two).first(head + entry)));
}
