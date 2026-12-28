#pragma once
// -- Tables / SHA-256: a file's fingerprint ----------------------------------------------------------------
// OBJECT:    sha256(), the 32 bytes that stand for a file's whole content (FIPS 180-4).
// INVARIANT: the bytes are those of the standard, whatever the machine; nothing allocates.
// ENFORCED:  test: test_sha256.cpp (the standard's own examples, and lengths on both sides of a block's end).
// SEE:       mode_table.hpp (the files); grand_microphones.hpp (its user: do these microphones belong to this
//            soundboard?). FIPS PUB 180-4, "Secure Hash Standard", sections 4.1.2, 4.2.2, 5 and 6.2, where
//            the names below come from.
//
// Some tables are made from others. The microphones' files are made for one soundboard, and with another one
// they would play a piano that does not exist, without anybody noticing. So they carry the fingerprint of the
// table that they were made from, and whoever puts the two together works it out anew and compares.
//
// How it goes. The bytes are cut into blocks of 64, the last ones filled up with a 1 bit, zeros and the
// length. Eight words of 32 bits, a to h, stand for everything read so far. Each block stirs them 64 times,
// each time with one more word made from the block, and what comes out is added to what was there. A change
// of a single bit anywhere changes about half of the bits at the end.
//
// The constants are the first 32 bits of the fractional parts of the square roots of the first eight primes
// and of the cube roots of the first 64. Here they stand as numbers, as the standard prints them.
//
// Not here: secrets. This tells files apart; it protects nothing.

#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <span>

namespace bdsm {

/// A fingerprint: 32 bytes, in the order in which it is written down.
using Sha256 = std::array<std::uint8_t, 32>;

namespace sha256_detail {

/// The cube roots' constants, one for each of a block's 64 rounds (4.2.2).
inline constexpr std::array<std::uint32_t, 64> kRound{
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
    0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};

/// One block of 64 bytes stirred into the eight words (6.2.2).
inline void stir(std::array<std::uint32_t, 8>& state, const std::uint8_t* block) noexcept {
  // 1. The block's 16 words, high byte first, and 48 more made from them.
  std::array<std::uint32_t, 64> w{};
  for (std::size_t t = 0; t < 16; ++t)
    w[t] = static_cast<std::uint32_t>(block[4 * t]) << 24 |
           static_cast<std::uint32_t>(block[4 * t + 1]) << 16 |
           static_cast<std::uint32_t>(block[4 * t + 2]) << 8 | static_cast<std::uint32_t>(block[4 * t + 3]);
  for (std::size_t t = 16; t < 64; ++t) {
    const std::uint32_t x = w[t - 15], y = w[t - 2];
    const std::uint32_t s0 = std::rotr(x, 7) ^ std::rotr(x, 18) ^ (x >> 3);
    const std::uint32_t s1 = std::rotr(y, 17) ^ std::rotr(y, 19) ^ (y >> 10);
    w[t] = s1 + w[t - 7] + s0 + w[t - 16];
  }
  // 2. The 64 rounds, on a copy.
  auto [a, b, c, d, e, f, g, h] = state;
  for (std::size_t t = 0; t < 64; ++t) {
    const std::uint32_t big1 = std::rotr(e, 6) ^ std::rotr(e, 11) ^ std::rotr(e, 25);
    const std::uint32_t choose = (e & f) ^ (~e & g);
    const std::uint32_t t1 = h + big1 + choose + kRound[t] + w[t];
    const std::uint32_t big0 = std::rotr(a, 2) ^ std::rotr(a, 13) ^ std::rotr(a, 22);
    const std::uint32_t most = (a & b) ^ (a & c) ^ (b & c);
    h = g, g = f, f = e, e = d + t1, d = c, c = b, b = a, a = t1 + big0 + most;
  }
  // 3. What comes out is added to what was there.
  const std::array<std::uint32_t, 8> out{a, b, c, d, e, f, g, h};
  for (std::size_t i = 0; i < 8; ++i) state[i] += out[i];
}

}  // namespace sha256_detail

/// The fingerprint of `bytes`: some 5 ms for a megabyte. Not for the audio thread.
[[nodiscard]] inline Sha256 sha256(std::span<const std::byte> bytes) noexcept {
  std::array<std::uint32_t, 8> state{0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
                                     0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
  std::array<std::uint8_t, 64> block{};
  // 1. The whole blocks.
  const std::size_t whole = bytes.size() / 64;
  for (std::size_t i = 0; i < whole; ++i) {
    for (std::size_t k = 0; k < 64; ++k) block[k] = std::to_integer<std::uint8_t>(bytes[64 * i + k]);
    sha256_detail::stir(state, block.data());
  }
  // 2. The rest, a 1 bit, zeros, and the length in bits in the last eight bytes: one block, or two if the
  //    length has no room behind the rest.
  const std::size_t rest = bytes.size() - 64 * whole;
  block.fill(0);
  for (std::size_t k = 0; k < rest; ++k) block[k] = std::to_integer<std::uint8_t>(bytes[64 * whole + k]);
  block[rest] = 0x80;
  if (rest >= 56) {
    sha256_detail::stir(state, block.data());
    block.fill(0);
  }
  const std::uint64_t bits = 8 * static_cast<std::uint64_t>(bytes.size());
  for (std::size_t k = 0; k < 8; ++k) block[63 - k] = static_cast<std::uint8_t>(bits >> (8 * k));
  sha256_detail::stir(state, block.data());
  // 3. The eight words, high byte first.
  Sha256 out{};
  for (std::size_t i = 0; i < 32; ++i) out[i] = static_cast<std::uint8_t>(state[i / 4] >> (24 - 8 * (i % 4)));
  return out;
}

}  // namespace bdsm
