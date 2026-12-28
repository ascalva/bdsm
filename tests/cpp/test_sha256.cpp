// -- Tests / Fingerprints: SHA-256 against the standard's own examples -------------------------------------
// OBJECT:    tables/sha256.hpp.
// INVARIANT: the fingerprints below are the standard's (FIPS 180-4's examples) and those that Python's
//            hashlib gives, which the tables' makers use.
// ENFORCED:  ctest, from this file.
// SEE:       sha256.hpp; tools/bdsmtools/mics/make.py (who writes such a fingerprint into a file).

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/tables/sha256.hpp"

namespace {

/// The fingerprint of a text, in hexadecimal digits.
std::string of(const std::string& text) {
  std::vector<std::byte> bytes;
  for (const char c : text) bytes.push_back(static_cast<std::byte>(c));
  std::string out;
  for (const std::uint8_t b : bdsm::sha256(bytes)) {
    constexpr const char* kDigit = "0123456789abcdef";
    out += kDigit[b >> 4], out += kDigit[b & 15];
  }
  return out;
}

}  // namespace

// Claim: the fingerprints are the standard's. Method: its examples of one block and of two, nothing at all,
// a million letters, and lengths from 55 to 65 bytes, where the end of the text, the 1 bit and the length
// share the last block or not (from Python's hashlib).
TEST_CASE("sha256: the standard's fingerprints", "[tables]") {
  CHECK(of("") == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
  CHECK(of("abc") == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
  CHECK(of("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq") ==
        "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
  CHECK(of(std::string(1000000, 'a')) == "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
  CHECK(of(std::string(55, 'x')) == "d5e285683cd4efc02d021a5c62014694958901005d6f71e89e0989fac77e4072");
  CHECK(of(std::string(56, 'x')) == "04c26261370ee7541549d16dee320c723e3fd14671e66a099afe0a377c16888e");
  CHECK(of(std::string(63, 'x')) == "75220b47218278e656f2013bb8f0c455a25eaf01e86c64924e9d48d89776d6f2");
  CHECK(of(std::string(64, 'x')) == "7ce100971f64e7001e8fe5a51973ecdfe1ced42befe7ee8d5fd6219506b5393c");
  CHECK(of(std::string(65, 'x')) == "9537c5fdf120482f7d58d25e9ed583f52c02b4e304ea814db1633ad565aed7e9");
}
