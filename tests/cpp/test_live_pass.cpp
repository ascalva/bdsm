// -- Tests / LivePass: the live board's two groups of threads give the bits of one thread -------------------
// OBJECT:    the tests of bdsm/assemblies/live_pass.hpp: a live board whose passes other threads do, on the
//            tests' pool with its disturbances and on the engine's own offline pool, held against the same
//            board on one thread, sample by sample.
// INVARIANT: both boards get the same pushes, which follow from how their rows move, as a string's do: so a
//            wrong bit anywhere spreads to everything after it.
// ENFORCED:  by construction.
// SEE:       ADR-0012 9 (test 8: any number of threads in each group, late or missing ones, any buffers);
//            live_pass.hpp; test_ahead_job.cpp (the job by itself); test_live_blocks.cpp (whether the bits
//            are the right ones).

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <random>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/assemblies/live_blocks.hpp"
#include "bdsm/assemblies/live_board.hpp"
#include "bdsm/assemblies/live_pass.hpp"
#include "bdsm/pools/block_pool.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/rt/executor.hpp"

#include "made_live_board.hpp"
#include "test_pool.hpp"
#include "watchdog.hpp"

namespace {

using bdsm::LiveBlockAudit;
using bdsm::LiveBlocks;
using bdsm::LiveBoard;
using bdsm::LivePass;
using bdsm::Status;
using bdsmtest::MadeLive;
using bdsmtest::pool::HookedParkWait;
using bdsmtest::pool::HookedSpinWait;
using bdsmtest::pool::kTsan;
using bdsmtest::pool::TestPool;
constexpr int kB = LiveBlocks::kSamples;

/// A made live board at 48 kHz.
struct Made {
  std::vector<std::byte> file;
  bdsm::ModeTable table;
  std::unique_ptr<bdsm::HeapArena> memory;
  LiveBoard board;
  explicit Made(unsigned seed) : file(MadeLive(seed).table().file()) {
    REQUIRE(table.open(file) == Status::ok);
    memory = std::make_unique<bdsm::HeapArena>(LiveBoard::required_bytes(table));
    REQUIRE(board.init(*memory, table, 48000.0) == Status::ok);
  }
};

/// Blocks of a board with a block of look-ahead, and the memory they lie in.
struct Blocks {
  bdsm::HeapArena memory;
  LiveBlocks blocks;
  explicit Blocks(const LiveBoard& b) : memory(LiveBlocks::required_bytes(b, 1)) {
    REQUIRE(blocks.init(memory, b, 1) == Status::ok);
  }
};

/// The samples of `samples` samples on both boards, the passes of one by ex's workers. The host's buffers
/// have 1 to 90 samples, each with a cap of its own; in between the state is read, now and then.
template <class Wait>
void against_one_thread(bdsm::rt::Executor& ex, unsigned seed, int samples) {
  const Made made(seed);
  Blocks one(made.board), many(made.board);
  bdsm::HeapArena memory(LivePass::required_bytes(many.blocks, ex.max_participants()));
  LivePass pass;
  REQUIRE(pass.init(memory, many.blocks, ex.max_participants()) == Status::ok);
  REQUIRE(pass.bind<Wait>(ex) == Status::ok);

  const auto rows = static_cast<std::size_t>(made.board.rows());
  std::vector<double> a(rows), b(rows), f(rows);
  std::mt19937 rng(seed);
  std::normal_distribution<double> g;
  std::uint64_t buffer = 0;
  bool same = true;
  bdsmtest::Watchdog dog("live pass", [](std::FILE*) {});
  for (int k = 0; k < samples;) {
    dog.tick();
    const int cap = 1 + static_cast<int>(rng() % static_cast<unsigned>(ex.max_participants()));
    REQUIRE(ex.begin_block(++buffer, ex.max_participants()) == Status::ok);
    if (pass.job().is_open()) REQUIRE(pass.ask(cap) == Status::ok);
    for (const int end = std::min(samples, k + 1 + static_cast<int>(rng() % 90)); k < end; ++k) {
      if (k % kB == 0) {
        const bool audit = (k / kB) % 3 != 0, edge = k % 97 == 0;
        if (edge && k > 0) {  // the state is read at a block's edge, and both go on from there
          pass.settle();
          one.blocks.settle();
          for (int n = 0; n < made.board.modes(); ++n)
            same = same && one.blocks.position(n) == many.blocks.position(n) &&
                   one.blocks.velocity(n) == many.blocks.velocity(n);
        }
        if (audit)
          one.blocks.pass<true>();
        else
          one.blocks.pass();
        one.blocks.begin();
        REQUIRE(pass.begin(cap, ((k / kB) + 1) % 3 != 0) == Status::ok);
        if (audit && !edge) {
          const LiveBlockAudit &x = one.blocks.audit(), &y = many.blocks.audit();
          same = same && x.port_work == y.port_work && x.dissipated == y.dissipated && x.before == y.before &&
                 x.after == y.after && x.gross_work == y.gross_work;
        }
      }
      one.blocks.free_moves(a.data());
      many.blocks.free_moves(b.data());
      for (std::size_t j = 0; j < rows; ++j) f[j] = 0.1 * g(rng) - 5.0 * a[j];
      one.blocks.push(f.data());
      many.blocks.push(f.data());
      same = same && a == b;
      for (int j = 0; j < made.board.rows(); ++j) same = same && one.blocks.flow(j) == many.blocks.flow(j);
      for (int j = 0; j < made.board.mics(); ++j)
        same = same && one.blocks.pressure(j) == many.blocks.pressure(j);
    }
    ex.end_block();
    REQUIRE(same);
  }
  pass.settle();
}

constexpr int kSamples = kTsan ? 400 : 6000;

}  // namespace

// Claim (ADR-0012's test 8, for the board): the rows, the microphones, the state and the energy's books are
// those of one thread to the last bit, for 1 to 8 threads that come late, stay away, stop and hesitate, with
// buffers that end anywhere.
TEST_CASE("live pass: the bits of one thread, with workers that come and go", "[live_pass][tsan]") {
  for (int p = 1; p <= bdsmtest::pool::max_spin_p(); ++p) {
    CAPTURE(p);
    TestPool<HookedSpinWait> ex({.workers = p - 1, .controls = bdsmtest::pool::all_controls(50U + p)});
    against_one_thread<HookedSpinWait>(ex, 20U + p, kSamples);
  }
}

// Claim: the same on waits that park, and on the engine's own offline pool.
TEST_CASE("live pass: the same on threads that park", "[live_pass][tsan]") {
  {
    TestPool<HookedParkWait> ex({.workers = 3, .controls = bdsmtest::pool::all_controls(60)});
    against_one_thread<HookedParkWait>(ex, 31, kSamples / 2);
  }
  bdsm::pools::OfflinePool ex(4);
  REQUIRE(ex.start(bdsm::pools::WorkerSetup{}, 3) == Status::ok);
  against_one_thread<bdsm::pools::OfflinePool::Wait>(ex, 32, kSamples / 2);
}

// Claim: blocks without look-ahead have no pass that could be done meanwhile, and are refused; so are blocks
// that are not ready, a cap out of range and an arena too small.
TEST_CASE("live pass: what it refuses", "[live_pass]") {
  const Made made(40);
  bdsm::HeapArena of_blocks(LiveBlocks::required_bytes(made.board, 0));
  LiveBlocks at_once, never;
  REQUIRE(at_once.init(of_blocks, made.board, 0) == Status::ok);
  Blocks ahead(made.board);
  bdsm::HeapArena memory(1 << 16);
  LivePass pass;
  CHECK(pass.begin(1) == Status::not_ready);
  CHECK(LivePass::required_bytes(at_once, 2) == 0);
  CHECK(pass.init(memory, at_once, 2) == Status::invalid_argument);
  CHECK(pass.init(memory, never, 2) == Status::invalid_argument);
  CHECK(LivePass::required_bytes(ahead.blocks, 0) == 0);
  CHECK(pass.init(memory, ahead.blocks, 0) == Status::invalid_argument);
  bdsm::HeapArena small(LivePass::required_bytes(ahead.blocks, 4) / 2);
  CHECK(pass.init(small, ahead.blocks, 4) == Status::out_of_memory);
  CHECK(pass.begin(1) == Status::not_ready);
  REQUIRE(pass.init(memory, ahead.blocks, 4) == Status::ok);
  CHECK(pass.begin(5) == Status::invalid_argument);
  CHECK(pass.begin(4) == Status::ok);
}
