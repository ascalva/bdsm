// Real-time building blocks: arena, memory in a keeper's hands, SPSC queue, floating-point control and
// denormal guard, SIMD helpers.
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <memory>
#include <span>
#include <string>
#include <type_traits>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/config.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/rt/denormal.hpp"
#include "bdsm/rt/memory_keeper.hpp"
#include "bdsm/rt/spsc_queue.hpp"
#include "bdsm/simd/simd.hpp"
#include "bdsm/version.hpp"

#include "memory_keeper_fixture.hpp"

TEST_CASE("version and sample type are reported", "[rt]") {
  REQUIRE(std::strlen(bdsm::version()) > 0);
  // The audio path is double unless this is the float configuration (BDSM_FLOAT).
#if defined(BDSM_FLOAT) && BDSM_FLOAT
  STATIC_REQUIRE(std::is_same_v<bdsm::sample_t, float>);
  STATIC_REQUIRE_FALSE(bdsm::kDoubleBuild);
  CHECK(std::strcmp(bdsm::sample_type_name(), "float") == 0);
#else
  STATIC_REQUIRE(std::is_same_v<bdsm::sample_t, double>);
  STATIC_REQUIRE(bdsm::kDoubleBuild);
  CHECK(std::strcmp(bdsm::sample_type_name(), "double") == 0);
#endif
}

TEST_CASE("arena hands out zeroed, aligned blocks and reports overflow", "[rt]") {
  bdsm::HeapArena arena(4096);
  auto a = arena.alloc<float>(10);
  auto b = arena.alloc<double>(3);
  REQUIRE(a.size() == 10);
  REQUIRE(b.size() == 3);
  REQUIRE(reinterpret_cast<std::uintptr_t>(a.data()) % bdsm::Arena::kAlign == 0);
  REQUIRE(reinterpret_cast<std::uintptr_t>(b.data()) % bdsm::Arena::kAlign == 0);
  for (float x : a) REQUIRE(x == 0.0f);
  REQUIRE(arena.used() == bdsm::Arena::bytes_for<float>(10) + bdsm::Arena::bytes_for<double>(3));
  REQUIRE_FALSE(arena.failed());

  auto big = arena.alloc<double>(100000);
  REQUIRE(big.empty());
  REQUIRE(arena.failed());
}

TEST_CASE("static arena works without the heap", "[rt]") {
  bdsm::StaticArena<1024> arena;
  auto a = arena.alloc<int>(16);
  REQUIRE(a.size() == 16);
  REQUIRE(arena.capacity() == 1024);
}

TEST_CASE("spsc queue preserves order and reports full and empty", "[rt]") {
  bdsm::HeapArena arena(4096);
  bdsm::SpscQueue<int> q;
  REQUIRE(q.init(arena, 4) == bdsm::Status::ok);
  REQUIRE(q.capacity() >= 4);
  int v = 0;
  REQUIRE_FALSE(q.pop(v));
  for (int i = 0; i < static_cast<int>(q.capacity()); ++i) REQUIRE(q.push(i));
  REQUIRE_FALSE(q.push(99));
  for (int i = 0; i < static_cast<int>(q.capacity()); ++i) {
    REQUIRE(q.pop(v));
    REQUIRE(v == i);
  }
  REQUIRE_FALSE(q.pop(v));
}

TEST_CASE("arena refuses a request whose byte count overflows", "[rt]") {
  bdsm::HeapArena arena(4096);
  // n sizeof(double) wraps to 8 bytes: the old check handed out n doubles in 64 bytes, and
  // zeroing them ran off the block.
  const std::size_t wraps = std::numeric_limits<std::size_t>::max() / sizeof(double) + 2;
  REQUIRE(arena.alloc<double>(wraps).empty());
  REQUIRE(arena.failed());
  REQUIRE(arena.used() == 0);
  arena.reset();
  // Exactly the space left fits; one more byte does not.
  REQUIRE(arena.alloc<double>(4096 / sizeof(double)).size() == 4096 / sizeof(double));
  REQUIRE_FALSE(arena.failed());
  REQUIRE(arena.alloc<char>(1).empty());
  REQUIRE(arena.failed());
}

namespace {

// A type aligned to the sharing granule, as a claim word or a participant's count is.
struct alignas(bdsm::rt::kSharingGranule) Granule {
  std::uint64_t word;
  friend bool operator==(const Granule&, const Granule&) = default;
};

// An arena on memory the test owns (Arena's protected constructor), which aligns its start to
// kAlign only: here at 64 mod 128, unlike StaticArena's and HeapArena's storage.
class BufferArena final : public bdsm::Arena {
 public:
  BufferArena(void* p, std::size_t bytes) noexcept : bdsm::Arena(p, bytes) {}
};

bool aligned_to(const void* p, std::size_t a) { return reinterpret_cast<std::uintptr_t>(p) % a == 0; }

// Six blocks, granule-aligned ones among 64-byte ones: the first two Granule blocks follow an
// odd number of 64-byte units (their first object needs 64 bytes of padding), the third an even
// number (it needs none, and the 64 bytes it counts lie after its objects).
struct Carving {
  static constexpr std::size_t required_bytes() noexcept {
    using A = bdsm::Arena;
    return A::bytes_for<char>(1) + A::bytes_for<Granule>(3) + A::bytes_for<double>(8) +
           A::bytes_for<Granule>(1) + A::bytes_for<float>(17) + A::bytes_for<Granule>(2);
  }

  bool ok = false;                  // every block carved
  const std::byte* base = nullptr;  // the first block's first byte: the arena's start
  std::array<std::size_t, 6> at{};  // each block's offset from it

  // Carves the six blocks from a fresh arena, checking after each what alloc promises: the
  // block aligned (to kAlign, a Granule block to its granule), zeroed, and inside the bytes it
  // consumed, which are exactly bytes_for. Stops at the first refusal, which consumes nothing.
  explicit Carving(bdsm::Arena& a) {
    REQUIRE(a.used() == 0);
    ok = take<char>(a, 1, 0) && take<Granule>(a, 3, 1) && take<double>(a, 8, 2) && take<Granule>(a, 1, 3) &&
         take<float>(a, 17, 4) && take<Granule>(a, 2, 5);
  }

 private:
  template <class T>
  bool take(bdsm::Arena& a, std::size_t n, std::size_t i) {
    const std::size_t before = a.used();
    const std::span<T> s = a.alloc<T>(n);
    if (s.empty()) {
      CHECK(a.used() == before);
      return false;
    }
    const auto* first = reinterpret_cast<const std::byte*>(s.data());
    if (i == 0) base = first;
    at[i] = static_cast<std::size_t>(first - base);
    CHECK(a.used() == before + bdsm::Arena::bytes_for<T>(n));
    CHECK(aligned_to(first, alignof(T) > bdsm::Arena::kAlign ? alignof(T) : bdsm::Arena::kAlign));
    CHECK(at[i] >= before);
    CHECK(at[i] + n * sizeof(T) <= a.used());
    for (const T& x : s) CHECK(x == T{});
    return true;
  }
};

}  // namespace

TEST_CASE("the arena keeps its 64-byte alignment and gives a granule-aligned type granules of its own",
          "[rt][arena]") {
  using A = bdsm::Arena;
  STATIC_REQUIRE(A::kAlign == 64);
  STATIC_REQUIRE(A::kAlign == bdsm::kCacheLine);
  STATIC_REQUIRE(bdsm::rt::kSharingGranule == 128);
  STATIC_REQUIRE(A::kMaxAlign == bdsm::rt::kSharingGranule);
  STATIC_REQUIRE(sizeof(Granule) == 128);
  STATIC_REQUIRE(alignof(Granule) == 128);
  // A type aligned to at most kAlign counts as before: n sizeof(T) rounded up to 64.
  STATIC_REQUIRE(A::bytes_for<double>(0) == 0);
  STATIC_REQUIRE(A::bytes_for<double>(1) == 64);
  STATIC_REQUIRE(A::bytes_for<double>(8) == 64);
  STATIC_REQUIRE(A::bytes_for<double>(9) == 128);
  STATIC_REQUIRE(A::bytes_for<char>(65) == 128);
  // A granule-aligned type counts the 64 bytes its first object can need, and nothing for none.
  STATIC_REQUIRE(A::bytes_for<Granule>(0) == 0);
  STATIC_REQUIRE(A::bytes_for<Granule>(1) == 192);
  STATIC_REQUIRE(A::bytes_for<Granule>(3) == 448);
  STATIC_REQUIRE(alignof(bdsm::StaticArena<1024>) == 128);
  STATIC_REQUIRE(Carving::required_bytes() == 64 + 448 + 64 + 192 + 128 + 320);
  // Plain numbers can have the same: for an array of which several threads write whole granules.
  STATIC_REQUIRE(A::bytes_for<double, A::kMaxAlign>(0) == 0);
  STATIC_REQUIRE(A::bytes_for<double, A::kMaxAlign>(16) == 192);
  STATIC_REQUIRE(A::bytes_for<double, A::kMaxAlign>(17) == 256);
  STATIC_REQUIRE(A::bytes_for<double, 8>(9) == 128);
  bdsm::HeapArena arena(64 + 192 + 64 + 192);
  for (int round = 0; round < 2; ++round) {
    REQUIRE(aligned_to(arena.alloc<double>(1).data(), 64));
    const std::size_t before = arena.used();
    const std::span<double> x = arena.alloc<double, A::kMaxAlign>(16);
    REQUIRE(x.size() == 16);
    CHECK((aligned_to(x.data(), 128) && arena.used() == before + 192 && x[15] == 0.0));
  }
  CHECK(arena.alloc<double, A::kMaxAlign>(1).empty());
}

TEST_CASE("both arenas' storage is 128-aligned, so a granule block's padding depends on the blocks before it",
          "[rt][arena]") {
  constexpr std::size_t kNeed = Carving::required_bytes();
  // The offsets on 128-aligned storage: the first two Granule blocks are padded by 64 bytes, the
  // third is not (its 64 counted bytes follow it).
  constexpr std::array<std::size_t, 6> kAt{0, 128, 512, 640, 768, 896};

  for (const std::size_t bytes : {kNeed, std::size_t{4096}, std::size_t{100000}, std::size_t{1} << 20}) {
    INFO("HeapArena of " << bytes << " bytes");
    bdsm::HeapArena heap(bytes);
    REQUIRE(heap.capacity() == bytes / bdsm::Arena::kAlign * bdsm::Arena::kAlign);
    const Carving c(heap);
    REQUIRE(c.ok);
    CHECK(aligned_to(c.base, 128));
    CHECK(c.at == kAt);
    CHECK(heap.used() == kNeed);
  }
  {
    // HeapArenas of 64 B to 4 KB in 20 rounds, each size kept in the even rounds and freed in the odd
    // ones: a heap with frees in between. An allocator may put a block asked at 64 bytes at 64 mod
    // 128. macOS's put none of a fresh process's first 64 there (round 0 alone, this check before
    // P3.2's check), but on such a heap it put about half of those of 64, 320 and 448 B there (P3.2's
    // check: 100, 99 and 100 of 200), every other size on 128. HeapArena asks for 128, so no arena
    // here starts off 128; one that asked for 64 had 30 of these 1,280 off 128 on this Mac.
    std::vector<std::unique_ptr<bdsm::HeapArena>> kept;
    std::vector<std::size_t> off;  // the sizes of the arenas that start off 128
    for (int round = 0; round < 20; ++round) {
      for (std::size_t i = 1; i <= 64; ++i) {
        auto heap = std::make_unique<bdsm::HeapArena>(64 * i);
        const std::span<char> first = heap->alloc<char>(1);
        REQUIRE(first.size() == 1);
        if (!aligned_to(first.data(), 128)) off.push_back(64 * i);
        if (round % 2 == 0) kept.push_back(std::move(heap));
      }
    }
    INFO("1,280 HeapArenas; off 128: "
         << off.size() << (off.empty() ? "" : ", the first of " + std::to_string(off[0]) + " B"));
    CHECK(off.empty());
  }
  {
    bdsm::StaticArena<kNeed> fixed;
    REQUIRE(fixed.capacity() == kNeed);
    const Carving c(fixed);
    REQUIRE(c.ok);
    CHECK(aligned_to(c.base, 128));
    CHECK(c.at == kAt);
    CHECK(fixed.used() == kNeed);
  }
  {
    // Storage at 64 mod 128 (an arena on the caller's memory): every Granule block is still on
    // its own granules and the same bytes are consumed, but the padding goes elsewhere: before
    // the third block rather than the first two.
    alignas(128) std::byte memory[kNeed + 128];
    BufferArena buffer(memory + 64, kNeed);
    REQUIRE(buffer.capacity() == kNeed);
    const Carving c(buffer);
    REQUIRE(c.ok);
    CHECK_FALSE(aligned_to(c.base, 128));
    CHECK(c.at == std::array<std::size_t, 6>{0, 64, 512, 576, 768, 960});
    CHECK(buffer.used() == kNeed);
  }
}

TEST_CASE("a required_bytes summed from bytes_for is exact with granule-aligned blocks", "[rt][arena]") {
  constexpr std::size_t kNeed = Carving::required_bytes();
  bdsm::HeapArena exact(kNeed);
  const Carving fits(exact);
  CHECK(fits.ok);
  CHECK(exact.used() == kNeed);
  CHECK(exact.used() == exact.capacity());
  CHECK_FALSE(exact.failed());
  // One byte less is one kAlign unit less: the last block, two Granules at an offset that needs
  // no padding, is refused although its objects would fit, since it consumes its bytes_for.
  bdsm::HeapArena short_by_one(kNeed - 1);
  REQUIRE(short_by_one.capacity() == kNeed - 64);
  const Carving refused(short_by_one);
  CHECK_FALSE(refused.ok);
  CHECK(refused.at[4] == 768);
  CHECK(short_by_one.failed());
  CHECK(short_by_one.used() == kNeed - bdsm::Arena::bytes_for<Granule>(2));
}

// SubArena (a block another arena handed out, carved again: a cluster's job plan at every
// prepare()). Claim: it carves as the owning arenas do, inside its block only, the same offsets on
// a block carved as granules as on 128-aligned storage, and refuses what its block cannot hold.
// Method: the six-block Carving on a block of Granules carved from a HeapArena after a 64-byte block
// (so the outer arena's bump pointer stood at 64 mod 128 before the granule padding), at the exact
// size and one granule less; then a block at 64 mod 128 and an empty block. Exact bytes, no tolerance.
TEST_CASE("a sub-arena carves inside its block, exactly as the arenas do", "[rt][arena]") {
  constexpr std::size_t kNeed = Carving::required_bytes();  // 9.5 granules
  constexpr std::size_t kGranules = (kNeed + sizeof(Granule) - 1) / sizeof(Granule);
  constexpr std::size_t kLeft = kGranules * sizeof(Granule) - kNeed;  // after the six blocks: 64
  static_assert(kLeft == 64);
  bdsm::HeapArena outer(4 * kNeed);
  REQUIRE(outer.alloc<char>(1).size() == 1);  // the next byte is at 64 mod 128
  // One granule more than the six blocks need: room for the block at 64 mod 128 below.
  const std::span<Granule> granules = outer.alloc<Granule>(kGranules + 1);
  REQUIRE(granules.size() == kGranules + 1);
  REQUIRE(aligned_to(granules.data(), 128));
  const std::span<Granule> block = granules.first(kGranules);
  {
    bdsm::SubArena sub(std::as_writable_bytes(block));
    CHECK(sub.capacity() == kNeed + kLeft);
    const Carving c(sub);
    REQUIRE(c.ok);
    // On a granule-aligned block the padding falls where it falls on the owning arenas' storage.
    CHECK(c.base == reinterpret_cast<const std::byte*>(block.data()));
    CHECK(c.at == std::array<std::size_t, 6>{0, 128, 512, 640, 768, 896});
    CHECK(sub.used() == kNeed);
    CHECK(sub.alloc<char>(kLeft).size() == kLeft);  // the block's last bytes
    CHECK(sub.alloc<char>(1).empty());              // full: nothing past the block
    CHECK(sub.failed());
    sub.reset();  // carved again from the start: what a rebuild does
    CHECK_FALSE(sub.failed());
    const Carving again(sub);
    CHECK(again.ok);
    CHECK(again.base == c.base);
  }
  {
    // One granule less (kNeed - 64 bytes): the last block is refused, as on such an arena.
    bdsm::SubArena sub(std::as_writable_bytes(block.first(kGranules - 1)));
    const Carving refused(sub);
    CHECK_FALSE(refused.ok);
    CHECK(sub.failed());
  }
  {
    // A byte block at 64 mod 128: the same bytes consumed, the padding elsewhere (as BufferArena's).
    const std::span<std::byte> bytes = std::as_writable_bytes(granules).subspan(64, kNeed);
    bdsm::SubArena sub(bytes);
    REQUIRE(sub.capacity() == kNeed);
    const Carving c(sub);
    REQUIRE(c.ok);
    CHECK(c.at == std::array<std::size_t, 6>{0, 64, 512, 576, 768, 960});
    CHECK(sub.used() == kNeed);
  }
  bdsm::SubArena none(std::span<std::byte>{});
  CHECK(none.capacity() == 0);
  CHECK(none.alloc<int>(1).empty());
  CHECK(none.failed());
}

TEST_CASE("the arena refuses a granule-aligned request that does not fit, or whose byte count overflows",
          "[rt][arena]") {
  {
    bdsm::HeapArena a(128);  // the object fits, its counted padding does not
    CHECK(a.alloc<Granule>(1).empty());
    CHECK(a.failed());
    CHECK(a.used() == 0);
  }
  {
    bdsm::HeapArena a(192);
    const std::span<Granule> g = a.alloc<Granule>(1);
    REQUIRE(g.size() == 1);
    CHECK(aligned_to(g.data(), 128));
    CHECK(a.used() == 192);
    CHECK(a.alloc<char>(1).empty());  // nothing left
    CHECK(a.failed());
  }
  {
    bdsm::HeapArena a(4096);
    CHECK(a.alloc<Granule>(32).empty());  // 4096 bytes of objects, 4160 counted
    CHECK(a.used() == 0);
    a.reset();
    CHECK(a.alloc<Granule>(31).size() == 31);  // 3968 + 64
    CHECK(a.used() == 4032);
    a.reset();
    // n sizeof(Granule) wraps to 128 bytes: refused, nothing consumed.
    const std::size_t wraps = std::numeric_limits<std::size_t>::max() / sizeof(Granule) + 2;
    CHECK(a.alloc<Granule>(wraps).empty());
    CHECK(a.failed());
    CHECK(a.used() == 0);
  }
}

// Claim: a block is in a keeper's hands from keep() until let_go(), another keep() or the object's end, and
// is given back once; the same block in the same hands is no news to the keeper; null, no block and no bytes
// keep nothing; two objects that swap give nothing back.
TEST_CASE("kept memory: given back once, before another block and when it goes", "[rt][kept]") {
  std::array<std::byte, 64> a{}, b{};
  bdsmtest::NotingKeeper one, two;
  {
    bdsm::rt::KeptMemory kept;
    CHECK_FALSE(kept.kept());
    CHECK(kept.keep(&one, a.data(), a.size()));
    CHECK((kept.kept() && one.holds.size() == 1 && one.holds.at(a.data()) == a.size()));
    CHECK(kept.keep(&one, a.data(), a.size()));
    CHECK(one.asked == 1);
    CHECK(kept.keep(&one, b.data(), 32));  // another block: the first one goes back
    CHECK((one.holds.size() == 1 && one.holds.at(b.data()) == 32));
    CHECK(kept.keep(&two, b.data(), 32));  // other hands
    CHECK((one.holds.empty() && two.holds.size() == 1));
    CHECK_FALSE(kept.keep(nullptr, b.data(), 32));
    CHECK((!kept.kept() && two.holds.empty()));
    CHECK_FALSE(kept.keep(&one, nullptr, 32));
    CHECK_FALSE(kept.keep(&one, a.data(), 0));
    CHECK(one.asked == 2);

    bdsm::rt::KeptMemory other;
    REQUIRE(kept.keep(&one, a.data(), a.size()));
    REQUIRE(other.keep(&two, b.data(), b.size()));
    kept.swap(other);
    CHECK((one.holds.size() == 1 && two.holds.size() == 1));
    other.let_go();
    other.let_go();
    CHECK((one.holds.empty() && two.holds.size() == 1));
  }
  CHECK(two.holds.empty());
  CHECK((one.wrong == 0 && two.wrong == 0));
}

// Claim: a keeper that refuses a block has nothing to give back, and it is asked again at the next keep().
TEST_CASE("kept memory: a refusal leaves nothing behind, and is asked again", "[rt][kept]") {
  std::array<std::byte, 64> a{};
  bdsmtest::NotingKeeper keeper;
  bdsm::rt::KeptMemory kept;
  keeper.refuses = true;
  CHECK_FALSE(kept.keep(&keeper, a.data(), a.size()));
  CHECK_FALSE(kept.kept());
  kept.let_go();
  CHECK((keeper.asked == 1 && keeper.wrong == 0));
  keeper.refuses = false;
  CHECK(kept.keep(&keeper, a.data(), a.size()));
  CHECK((keeper.asked == 2 && keeper.holds.size() == 1));
}

// Claim: a heap arena gives the whole block to the keeper, everything that is carved from it, and has it back
// before the block is freed, also where the arena is no longer in use; one without a block has nothing to
// give. (That the memory is still there the fixture reads: AddressSanitizer would say if it were not.)
TEST_CASE("kept memory: a heap arena's block is given back before it is freed", "[rt][arena][kept]") {
  bdsmtest::NotingKeeper keeper;
  {
    bdsm::HeapArena arena(4096), none(0);
    CHECK(arena.keep(&keeper));
    CHECK_FALSE(none.keep(&keeper));
    REQUIRE(keeper.holds.size() == 1);
    const auto [block, bytes] = *keeper.holds.begin();
    CHECK(bytes == 4096);
    const std::span<double> carved = arena.alloc<double>(100);
    CHECK(static_cast<const void*>(carved.data()) >= block);
    CHECK(static_cast<const void*>(carved.data() + carved.size()) <=
          static_cast<const std::byte*>(block) + bytes);
    CHECK_FALSE(arena.keep(nullptr));
    CHECK(keeper.holds.empty());
    CHECK(arena.keep(&keeper));
    arena.reset();
    CHECK(keeper.holds.size() == 1);
  }
  CHECK((keeper.holds.empty() && keeper.wrong == 0));
}

TEST_CASE("a failed spsc queue init leaves an empty queue", "[rt]") {
  bdsm::HeapArena arena(4096);
  bdsm::SpscQueue<int> q;
  REQUIRE(q.init(arena, 15) == bdsm::Status::ok);
  REQUIRE(q.capacity() == 15);
  REQUIRE(q.push(7));
  int v = 0;
  REQUIRE(q.pop(v));
  REQUIRE(v == 7);
  // Head and tail are both 1 now, so the re-init must reset each of them: with tail reset
  // and head left at 1, push writes through the empty span (mask 0: next = 0 != head);
  // with head reset and tail left at 1, pop reads from it.
  // A re-init on the rest of the arena fails (1024 ints need 4096 bytes). The old init kept
  // the stale mask, head and tail: push wrote through the empty span and pop read from it.
  REQUIRE(q.init(arena, 1000) == bdsm::Status::out_of_memory);
  REQUIRE(q.capacity() == 0);
  REQUIRE_FALSE(q.push(42));
  REQUIRE_FALSE(q.pop(v));
  // Capacities near the size_t range are out_of_memory: capacity + 1 used to wrap (a queue
  // of 1 for SIZE_MAX), or the doubling overflowed into an endless loop.
  REQUIRE(q.init(arena, std::numeric_limits<std::size_t>::max()) == bdsm::Status::out_of_memory);
  REQUIRE(q.init(arena, std::numeric_limits<std::size_t>::max() / 2) == bdsm::Status::out_of_memory);
  REQUIRE(q.capacity() == 0);
  REQUIRE_FALSE(q.push(42));
}

TEST_CASE("denormal guard flushes subnormal results", "[rt]") {
  volatile float tiny = std::numeric_limits<float>::min();  // smallest normal
  {
    bdsm::DenormalGuard guard;
    REQUIRE(bdsm::DenormalGuard::active());
    volatile float r = tiny * 0.25f;  // would be subnormal
    REQUIRE(r == 0.0f);
  }
}

namespace {

// Puts the calling thread's control register back as the test found it, however the test ends.
struct FpControlRestore {
  std::uint64_t saved = bdsm::rt::read_fp_control();
  FpControlRestore() = default;
  FpControlRestore(const FpControlRestore&) = delete;
  FpControlRestore& operator=(const FpControlRestore&) = delete;
  ~FpControlRestore() { bdsm::rt::write_fp_control(saved); }
};

// The job code calls both from its nonblocking job functions: this caller is compiled under the
// test targets' -Werror=function-effects, so a blocking effect in either fails the build.
std::uint64_t fp_control_round_trip() noexcept BDSM_NONBLOCKING {
  const std::uint64_t v = bdsm::rt::read_fp_control();
  bdsm::rt::write_fp_control(v);
  return bdsm::rt::read_fp_control();
}

// tiny / 4 on the calling thread: 2^-128 (a subnormal) with IEEE subnormals, 0 under FTZ.
float quarter_of_smallest_normal() {
  volatile float tiny = std::numeric_limits<float>::min();
  volatile float r = tiny * 0.25f;
  return r;
}

}  // namespace

TEST_CASE("the floating-point control register round-trips, and FTZ is set and restored through it",
          "[rt][fp]") {
  const FpControlRestore restore;
  const std::uint64_t own = bdsm::rt::read_fp_control();
  REQUIRE_FALSE(bdsm::DenormalGuard::active());  // a test thread starts with IEEE subnormals
  CHECK(fp_control_round_trip() == own);
  CHECK(bdsm::rt::read_fp_control() == own);

  // DenormalGuard sets FTZ through write_fp_control and puts back the register it read.
  std::uint64_t flushing = 0;
  {
    const bdsm::DenormalGuard guard;
    flushing = bdsm::rt::read_fp_control();
  }
  CHECK(bdsm::rt::read_fp_control() == own);
  CHECK(flushing != own);

  // A flushing caller's register written on this thread flushes here, as a worker loads the
  // caller's state at its first claim ...
  bdsm::rt::write_fp_control(flushing);
  CHECK(bdsm::rt::read_fp_control() == flushing);
  CHECK(bdsm::DenormalGuard::active());
  CHECK(quarter_of_smallest_normal() == 0.0f);
  // ... and its own register written back keeps subnormals again, as the worker restores its
  // own at the job's exit.
  bdsm::rt::write_fp_control(own);
  CHECK(bdsm::rt::read_fp_control() == own);
  CHECK_FALSE(bdsm::DenormalGuard::active());
  CHECK(quarter_of_smallest_normal() == std::ldexp(1.0f, -128));
}

TEST_CASE("a job's copy of the control state keeps the control bits and drops the status flags", "[rt][fp]") {
  const FpControlRestore restore;
  const std::uint64_t own = bdsm::rt::read_fp_control();
#if defined(BDSM_DENORMAL_X86)
  // MXCSR's six sticky exception flags (bits 0-5) are status, not control (ADR-0003 2.4 item 3:
  // the control state is what a worker loads).
  STATIC_REQUIRE(bdsm::rt::kFpStatusFlags == 0x3F);
  bdsm::rt::write_fp_control(own | 0x3F);  // every flag raised by hand
  CHECK((bdsm::rt::read_fp_control() & 0x3F) == 0x3F);
  CHECK(bdsm::rt::fp_control_copy() == (own & ~std::uint64_t{0x3F}));
  bdsm::rt::write_fp_control(own & ~std::uint64_t{0x3F});
  volatile double one = 1.0;
  volatile double third = one / 3.0;  // inexact: raises PE (bit 5) by itself
  (void)third;
  CHECK((bdsm::rt::read_fp_control() & 0x20) != 0);
  CHECK(bdsm::rt::fp_control_copy() == (own & ~std::uint64_t{0x3F}));
  bdsm::rt::write_fp_control(own);
#else
  // FPCR (AArch64) holds control bits only: the copy is the register.
  STATIC_REQUIRE(bdsm::rt::kFpStatusFlags == 0);
  CHECK(bdsm::rt::fp_control_copy() == own);
#endif
  // The copy keeps the control bits: a flushing caller's copy flushes where a worker writes it.
  std::uint64_t copy = 0;
  {
    const bdsm::DenormalGuard guard;
    copy = bdsm::rt::fp_control_copy();
  }
  REQUIRE_FALSE(bdsm::DenormalGuard::active());
  CHECK((copy & bdsm::rt::kFpStatusFlags) == 0);
  bdsm::rt::write_fp_control(copy);
  CHECK(bdsm::DenormalGuard::active());
  CHECK(quarter_of_smallest_normal() == 0.0f);
}

TEST_CASE("simd dot and abs_sum match a plain loop", "[rt]") {
  float a[19];
  float b[19];
  float ref = 0.0f;
  float ref_abs = 0.0f;
  for (int i = 0; i < 19; ++i) {
    a[i] = static_cast<float>(i) - 9.0f;
    b[i] = 0.5f * static_cast<float>(i);
    ref += a[i] * b[i];
    ref_abs += a[i] < 0 ? -a[i] : a[i];
  }
  REQUIRE(bdsm::simd::dot(a, b, 19) == ref);  // exact: all products and sums are small integers/halves
  REQUIRE(bdsm::simd::abs_sum(a, 19) == ref_abs);
}
