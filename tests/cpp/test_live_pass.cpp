// -- Tests / LivePass: the live board's passes on threads of their own give the bits of one thread ---------
// OBJECT:    the tests of bdsm/assemblies/live_pass.hpp and live_ahead.hpp: a live board whose passes a pool
//            makes ahead of the samples, on the tests' pools with their disturbances and on the engine's own
//            offline pool, held against the same board on one thread, sample by sample.
// INVARIANT: both boards get the same pushes, which follow from how their rows move, as a string's do: so a
//            wrong bit anywhere spreads to everything after it.
// ENFORCED:  by construction.
// SEE:       ADR-0012 9 (test 8: any number of threads, late or missing ones, any buffers); live_pass.hpp;
//            test_ahead_job.cpp (the job by itself); test_live_blocks.cpp, test_live_body.cpp (whether the
//            bits are the right ones, and the samples' own parts on threads).

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <random>
#include <thread>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/assemblies/live_ahead.hpp"
#include "bdsm/assemblies/live_blocks.hpp"
#include "bdsm/assemblies/live_board.hpp"
#include "bdsm/assemblies/live_body.hpp"
#include "bdsm/assemblies/live_pass.hpp"
#include "bdsm/pools/block_pool.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/rt/executor.hpp"

#include "made_live_board.hpp"
#include "test_pool.hpp"
#include "watchdog.hpp"

namespace {

using bdsm::LiveBlocks;
using bdsm::LiveBoard;
using bdsm::LiveBody;
using bdsm::LiveBodyAhead;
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

/// Blocks of a board with one or two blocks of look-ahead, and the memory they lie in.
struct Blocks {
  bdsm::HeapArena memory;
  LiveBlocks blocks;
  Blocks(const LiveBoard& b, int ahead) : memory(LiveBlocks::required_bytes(b, ahead)) {
    REQUIRE(blocks.init(memory, b, ahead) == Status::ok);
  }
};

/// `samples` samples on two boards, one on one thread, the other with its passes on ex's workers. The host's
/// buffers have 1 to 90 samples, with caps of their own; between two blocks the state is read, now and then.
template <class Wait>
void against_one_thread(bdsm::rt::Executor& ex, unsigned seed, int samples, int ahead) {
  const Made made(seed);
  Blocks one(made.board, ahead), many(made.board, ahead);
  bdsm::HeapArena memory(LivePass<LiveBlocks>::required_bytes(many.blocks, ex.max_participants()));
  LivePass<LiveBlocks> pass;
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
        if (k > 0 && k % 37 == 0) {  // the state is read at a block's edge, and both go on from there
          pass.finish();
          one.blocks.settle();
          many.blocks.settle();
          for (int n = 0; n < made.board.modes(); ++n)
            same = same && one.blocks.position(n) == many.blocks.position(n) &&
                   one.blocks.velocity(n) == many.blocks.velocity(n);
        }
        if (!one.blocks.passed()) one.blocks.pass();
        one.blocks.begin();
        REQUIRE(pass.begin(cap) == Status::ok);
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
  pass.finish();
}

/// The same for a whole live board under strings that answer: the ends, the forces on them and the sound.
/// Now and then somebody asks for the energy, inside a block too; between two samples the state is taken out
/// and the motion goes on from there, or both are laid to rest.
template <class Wait>
void body_against_one_thread(bdsm::rt::Executor& ex, unsigned seed, int samples, int ahead) {
  const Made made(seed);
  const int most = ex.max_participants();
  bdsm::HeapArena of_one(LiveBody::required_bytes(made.board, ahead)),
      of_many(LiveBodyAhead::required_bytes(made.board, ahead, most));
  LiveBody one;
  LiveBodyAhead many;
  std::mt19937 rng(seed);
  std::normal_distribution<double> g;
  std::vector<double> z(static_cast<std::size_t>(2 * made.board.strings())), r(z.size());
  for (double& x : z) x = 3.0 + std::fabs(g(rng));
  REQUIRE((one.init(of_one, made.board, ahead) == Status::ok && one.take_strings(z.data()) == Status::ok));
  REQUIRE((many.init(of_many, made.board, ahead, most) == Status::ok &&
           many.take_strings(z.data()) == Status::ok));
  CHECK(many.bind<Wait>(ex) == (most > 1 ? Status::ok : Status::not_ready));
  REQUIRE((many.built() && many.ready() && many.rows() == one.rows() && many.mics() == one.mics()));

  std::uint64_t buffer = 0;
  bool same = true;
  bdsmtest::Watchdog dog("live body, its passes ahead", [](std::FILE*) {});
  for (int k = 0, m = 0; k < samples;) {
    dog.tick();
    REQUIRE(ex.begin_block(++buffer, ex.max_participants()) == Status::ok);
    many.begin_buffer(static_cast<int>(rng() % static_cast<unsigned>(most + 2)));
    for (const int end = std::min(samples, k + 1 + static_cast<int>(rng() % 90)); k < end; ++k) {
      if (m == 0) one.begin(), many.begin();
      m = (m + 1) % kB;
      for (std::size_t i = 0; i < r.size(); ++i) r[i] = 0.1 * g(rng) + 2.0 * one.flow(static_cast<int>(i));
      one.sample(r.data());
      many.sample(r.data());
      for (int i = 0; i < one.rows(); ++i)
        same = same && one.flow(i) == many.flow(i) && one.move(i) == many.move(i) &&
               one.force(i) == many.force(i);
      for (int j = 0; j < one.mics(); ++j) same = same && one.pressure(j) == many.pressure(j);
      if (k % 101 == 5) {
        const bdsm::BoardSampleAudit a = one.audit_sample(), b = many.audit_sample();
        same = same && a.energy == b.energy && a.dissipated == b.dissipated && a.gross_work == b.gross_work;
      }
      if (k % 89 == 7) same = same && one.energy() == many.energy();
      if (k % 211 == 100) one.stop(), many.stop(), m = 0;
      if (k % 503 == 400) one.clear(), many.clear(), m = 0;
    }
    ex.end_block();
    REQUIRE(same);
  }
  many.unbind();
}

constexpr int kSamples = kTsan ? 400 : 6000;

}  // namespace

// Claim (ADR-0012's test 8, for the board): the rows, the microphones and the state are those of one thread
// to the last bit, for 1 to 5 participants, which come late, stay away, stop and hesitate, with buffers that
// end anywhere, and with passes one block ahead and two.
TEST_CASE("live pass: the bits of one thread, with workers that come and go", "[live_pass][tsan]") {
  for (int p = 1; p <= std::min(bdsmtest::pool::max_spin_p(), 5); ++p) {
    CAPTURE(p);
    TestPool<HookedSpinWait> pool({.workers = p - 1, .controls = bdsmtest::pool::all_controls(50U + p)});
    for (const int ahead : {1, 2}) against_one_thread<HookedSpinWait>(pool, 20U + p, kSamples / 2, ahead);
  }
}

// Claim (ADR-0012's test 8, for the whole board): the same for a live board under strings, where somebody
// asks for the energy, takes the state out or lays the board to rest at any sample; also on waits that park.
TEST_CASE("live pass: a live board under strings, the bits of one thread", "[live_pass][live_body][tsan]") {
  for (int p = 1; p <= std::min(bdsmtest::pool::max_spin_p(), 5); ++p) {
    CAPTURE(p);
    TestPool<HookedSpinWait> pool({.workers = p - 1, .controls = bdsmtest::pool::all_controls(80U + p)});
    for (const int ahead : {1, 2})
      body_against_one_thread<HookedSpinWait>(pool, 40U + p, kSamples / 4, ahead);
  }
  TestPool<HookedParkWait> pool({.workers = 3, .controls = bdsmtest::pool::all_controls(62)});
  body_against_one_thread<HookedParkWait>(pool, 51, kSamples / 4, 2);
}

// Claim: the same on waits that park, and on the engine's own offline pool.
TEST_CASE("live pass: the same on threads that park", "[live_pass][tsan]") {
  {
    TestPool<HookedParkWait> pool({.workers = 3, .controls = bdsmtest::pool::all_controls(60)});
    against_one_thread<HookedParkWait>(pool, 31, kSamples / 2, 1);
  }
  bdsm::pools::OfflinePool pool(4);
  REQUIRE(pool.start(bdsm::pools::WorkerSetup{}, 3) == Status::ok);
  against_one_thread<bdsm::pools::OfflinePool::Wait>(pool, 32, kSamples / 2, 2);
}

// Claim: blocks without look-ahead have no pass that could be done meanwhile, and are refused; so are blocks
// that are not ready, a cap out of range and an arena too small.
TEST_CASE("live pass: what it refuses", "[live_pass]") {
  const Made made(40);
  bdsm::HeapArena of_blocks(LiveBlocks::required_bytes(made.board, 0));
  LiveBlocks at_once, never;
  REQUIRE(at_once.init(of_blocks, made.board, 0) == Status::ok);
  Blocks ahead(made.board, 2);
  bdsm::HeapArena memory(1 << 16);
  LivePass<LiveBlocks> pass;
  CHECK(pass.begin(1) == Status::not_ready);
  CHECK(LivePass<LiveBlocks>::required_bytes(at_once, 2) == 0);
  CHECK(pass.init(memory, at_once, 2) == Status::invalid_argument);
  CHECK(pass.init(memory, never, 2) == Status::invalid_argument);
  CHECK(LivePass<LiveBlocks>::required_bytes(ahead.blocks, 0) == 0);
  CHECK(pass.init(memory, ahead.blocks, 0) == Status::invalid_argument);
  bdsm::HeapArena small(LivePass<LiveBlocks>::required_bytes(ahead.blocks, 4) / 2);
  CHECK(pass.init(small, ahead.blocks, 4) == Status::out_of_memory);
  CHECK(pass.begin(1) == Status::not_ready);
  REQUIRE(pass.init(memory, ahead.blocks, 4) == Status::ok);
  CHECK(pass.begin(5) == Status::invalid_argument);
  CHECK(pass.begin(4) == Status::ok);
}

// Claim: passes that are open when a host's buffer ends are offered to the group in the next one, before the
// caller comes to another block; more participants than there is room for count as those; and rest() leaves
// nothing open. Method: a block begins while the pool has none, so that nobody comes; then the pool's begins,
// and the caller waits for the passes, which it doesn't make itself.
TEST_CASE("live pass: passes that the last buffer has left", "[live_pass][live_body][tsan]") {
  if (bdsmtest::pool::max_spin_p() < 3) return;
  const Made made(42);
  const std::vector<double> z(static_cast<std::size_t>(2 * made.board.strings()), 4.0);
  bdsm::HeapArena memory(LiveBodyAhead::required_bytes(made.board, 2, 3));
  TestPool<HookedSpinWait> pool({.workers = 2});
  LiveBodyAhead body;
  REQUIRE((body.init(memory, made.board, 2, 3) == Status::ok && body.take_strings(z.data()) == Status::ok));
  REQUIRE(body.bind<HookedSpinWait>(pool) == Status::ok);
  bdsmtest::Watchdog dog("live pass, the next buffer", [&pool](std::FILE* f) { pool.dump(f); });
  body.begin_buffer(3);
  body.begin();
  CHECK((body.job().open_rounds() == 2 && !body.job().done()));
  REQUIRE(pool.begin_block(1, 3) == Status::ok);
  body.begin_buffer(1000);
  while (!body.job().done()) std::this_thread::yield();
  CHECK(body.job().open_rounds() == 2);
  body.rest();
  CHECK((!body.job().is_open() && body.job().left_to_caller() == 0));
  pool.end_block();
  body.unbind();
}

// Claim: without a group, or without a pool for it, the caller makes the passes itself, whatever the
// look-ahead; and a body that is built anew goes on as one that never was. What cannot be is refused, and
// leaves a body that is not ready, also if it fails only at the group's memory.
TEST_CASE("live pass: a live body without threads, and one built anew", "[live_pass][live_body]") {
  const Made made(41);
  const std::vector<double> z(static_cast<std::size_t>(2 * made.board.strings()), 4.0);
  std::vector<double> r(z.size());
  bdsm::HeapArena memory(8 * LiveBodyAhead::required_bytes(made.board, 2, 3));
  LiveBodyAhead many;
  CHECK((LiveBodyAhead::required_bytes(made.board, 0, 2) == 0 &&
         LiveBodyAhead::required_bytes(made.board, 1, 0) == 0 &&
         LiveBodyAhead::required_bytes(made.board, 3, 2) == 0));
  CHECK(many.init(memory, made.board, 0, 2) == Status::invalid_argument);
  CHECK(many.init(memory, made.board, 1, 65) == Status::invalid_argument);
  for (const auto& [ahead, most] : {std::pair{0, 1}, {1, 1}, {1, 3}, {2, 3}}) {
    CAPTURE(ahead, most);
    bdsm::HeapArena of_one(LiveBody::required_bytes(made.board, ahead));
    LiveBody one;
    REQUIRE((one.init(of_one, made.board, ahead) == Status::ok && one.take_strings(z.data()) == Status::ok));
    bdsm::HeapArena small(LiveBody::required_bytes(made.board, ahead) / 2);
    CHECK(many.init(small, made.board, ahead, most) == Status::out_of_memory);
    bdsm::HeapArena nearly(LiveBodyAhead::required_bytes(made.board, ahead, most) - 1024);
    CHECK(many.init(nearly, made.board, ahead, most) == Status::out_of_memory);
    CHECK((!many.built() && many.take_strings(z.data()) == Status::invalid_argument && !many.ready()));
    REQUIRE((many.init(memory, made.board, ahead, most) == Status::ok &&
             many.take_strings(z.data()) == Status::ok));
    many.begin_buffer(3);
    bool same = true;
    for (int k = 0; k < 20; ++k) {
      if (k == 9) one.stop(), many.stop();
      one.begin(), many.begin();
      for (int m = 0; m < kB; ++m) {
        for (std::size_t i = 0; i < r.size(); ++i)
          r[i] = std::sin(0.1 * k + static_cast<double>(i)) + one.flow(static_cast<int>(i));
        one.sample(r.data()), many.sample(r.data());
        for (int i = 0; i < one.rows(); ++i) same = same && one.flow(i) == many.flow(i);
      }
    }
    CHECK(same);
  }
}
