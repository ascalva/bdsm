// -- Benchmarks / FullPiano: a whole piano in blocks of 32 samples, on one thread and on four --------------
// OBJECT:    what the piano costs with everything in it but the microphones: 236 strings, their felts and
//            hammers, the board of the Steinway B's size with its loop closed, the control layer and the case
//            (BM_FullPiano).
// INVARIANT: the work of a block is a real piano's: the strings and hammers are the default piano's, the
//            board has the sizes of the B's, and every string rings. Only the board's numbers are made up,
//            and the strings hardly feel it (MadeLoop::Size::coupling), so that nothing can grow that a
//            made-up board might feed.
// ENFORCED:  structural: an entry whose piano does not build is an error in the output, and so is one whose
//            strings have fallen asleep; the times are held by nothing: compare.py sets them against
//            baseline.json, and only reports unless BDSM_BENCH_STRICT=1.
// SEE:       assemblies/full_player.hpp (who plays); bench_loop.cpp and bench_block_board.cpp (the same
//            piano's strings, struck keys and board by themselves); bench_microphones.cpp (what is not here).
//
//   BM_FullPiano/pedal/P    a call of 128 samples, four blocks. A key is struck in every fourth call, 23 a
//                           second, up and down the keyboard, and let go twelve calls later.
//
//   pedal = 0               up: every damper rests but on the keys that are held, and the strings under
//                           dampers go by their own partials
//   pedal = 64              halfway, the dearest place: every damped string goes by small steps, and is asked
//                           how it would push before the loop is closed for good
//   pedal = 127             down: all strings are free
//   P = 1, 4                participants of the pool, which has no real-time class here
//
// ns_per_sample is the time that passes for each sample; at 48 kHz one lasts 20,833 ns. The clock is the one
// on the wall, because with P = 4 most of the work is other threads'. On a machine that does something else
// at the same time the four wait for each other, and such a number says little.

#include <cstddef>
#include <cstdint>
#include <memory>
#include <thread>

#include <benchmark/benchmark.h>

#include "bdsm/assemblies/full_piano.hpp"
#include "bdsm/assemblies/full_player.hpp"
#include "bdsm/assemblies/loop_sources.hpp"
#include "bdsm/assemblies/piano_spec.hpp"
#include "bdsm/assemblies/piano_strings.hpp"
#include "bdsm/config.hpp"
#include "bdsm/junctions/loop_board.hpp"
#include "bdsm/junctions/loop_strings.hpp"
#include "bdsm/pools/block_pool.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/rt/denormal.hpp"
#include "bdsm/rt/executor.hpp"
#include "bdsm/rt/sync.hpp"

#include "made_loop_table.hpp"

namespace {

using bdsm::Status;

constexpr double kFs = 48000.0;
constexpr int kCall = 128;    ///< samples that a call asks for
constexpr int kEvery = 4;     ///< a key is struck in one of so many calls
constexpr int kHeld = 3;      ///< and let go when so many more have been struck
constexpr int kMostPlay = 4;  ///< participants at the most

/// Ears that only say up to where they could be heard.
struct NobodyListens : bdsm::NoEars {
  [[nodiscard]] static std::int64_t heard_after(std::int64_t blocks) noexcept {
    return blocks * bdsm::kLoopBlock;
  }
};

/// The piano, made once for all entries: closing its two loops takes a second.
struct Piano {
  using Board = bdsm::LoopBoard<double>;
  using Player = bdsm::FullPlayer<Board, NobodyListens>;

  Piano() : spec(std::make_unique<bdsm::PianoSpec>(bdsm::default_piano_spec(kFs))) {
    bdsmtest::MadeLoop::Size size = bdsmtest::MadeLoop::grand();
    size.coupling = 1e-2;
    made = std::make_unique<bdsmtest::MadeLoop>(size);
    if (made->status != Status::ok || !bdsm::LoopSources::fits(*spec, made->loop)) return;
    of_board = std::make_unique<bdsm::HeapArena>(Board::required_bytes(made->loop));
    bdsm::HeapArena of_strings(bdsm::PianoStringTable::required_bytes(*spec));
    bdsm::PianoStringTable strings;
    if (board.init(*of_board, made->loop) != Status::ok ||
        bdsm::make_piano_strings(*spec, of_strings, strings) != Status::ok)
      return;
    bdsm::FullPlayerPlan plan;
    plan.piano.piano = spec.get();
    plan.piano.table = &strings;
    plan.piano.mics = mics;
    plan.max_participants = kMostPlay;
    player = std::make_unique<Player>();
    ok = player->init(plan, board, ears) == Status::ok;
  }

  /// A message at the start of the coming call.
  void send(int status, int a, int b) noexcept {
    bdsm::TimedMidi m;
    m.size = 3;
    m.bytes[0] = static_cast<std::uint8_t>(status);
    m.bytes[1] = static_cast<std::uint8_t>(a);
    m.bytes[2] = static_cast<std::uint8_t>(b);
    player->send(m);
  }
  /// From rest: every key is struck once with the pedal down, one in each block, and the pedal goes where it
  /// is to stay. Then all of this has been played.
  void start(int pedal) {
    player->reset();
    send(0xB0, 64, 127);
    for (int k = 0; k < bdsm::PianoSpec::kKeys; ++k) {
      send(0x90, bdsm::PianoSpec::kLowestNote + k, 100);
      player->play(bdsm::kLoopBlock, 1);
    }
    for (int k = 0; k < bdsm::PianoSpec::kKeys; ++k) send(0x80, bdsm::PianoSpec::kLowestNote + k, 64);
    send(0xB0, 64, pedal);
    player->play(512, 1), player->play(512, 1);
    calls = 0;
  }
  /// A call, on so many threads.
  void call(int participants) noexcept {
    if (calls % kEvery == 0) {
      const std::int64_t n = calls / kEvery;
      send(0x90, key_of(n), 80);
      if (n >= kHeld) send(0x80, key_of(n - kHeld), 64);
    }
    ++calls;
    player->play(kCall, participants);
  }
  /// The note that is struck as number n: 37 has no divisor in common with 88, so all have their turn.
  static int key_of(std::int64_t n) noexcept {
    return bdsm::PianoSpec::kLowestNote + static_cast<int>(n * 37 % bdsm::PianoSpec::kKeys);
  }

  std::unique_ptr<bdsm::PianoSpec> spec;
  std::unique_ptr<bdsmtest::MadeLoop> made;
  std::unique_ptr<bdsm::HeapArena> of_board;
  Board board;
  NobodyListens ears;
  bdsm::VirtualMicSpec mics[2] = {{0.0, 0.0, 1.0}, {0.5, 0.0, 1.0}};  ///< for the case's way through the air
  std::unique_ptr<Player> player;
  std::int64_t calls = 0;  ///< since start()
  bool ok = false;         ///< everything was built
};

/// The overview's call.
void BM_FullPiano(benchmark::State& state) {
  using Pool = bdsm::pools::BlockPool<bdsm::rt::SpinWait>;
  const int pedal = static_cast<int>(state.range(0)), participants = static_cast<int>(state.range(1));
  bdsm::DenormalGuard guard;
  static Piano piano;
  if (!piano.ok) {
    state.SkipWithError("the piano was not built");
    return;
  }
  std::unique_ptr<Pool> pool;
  if (participants > 1) {
    pool = std::make_unique<Pool>(participants);
    if (static_cast<int>(std::thread::hardware_concurrency()) < participants ||
        pool->start(bdsm::pools::WorkerSetup{}, participants - 1) != Status::ok) {
      state.SkipWithMessage("fewer cores than participants, or the pool did not start");
      return;
    }
  }
  piano.start(pedal);
  piano.player->finish();
  if (pool != nullptr && piano.player->bind<bdsm::rt::SpinWait>(*pool) != Status::ok) {
    state.SkipWithError("the pool was refused");
    return;
  }
  std::uint64_t block = 0;
  for (auto _ : state) {
    if (pool != nullptr && pool->begin_block(++block, participants) != Status::ok) {
      state.SkipWithError("the pool did not open a block");
      break;
    }
    piano.call(participants);
    if (pool != nullptr) pool->end_block();
  }
  piano.player->finish();
  piano.player->unbind();
  const bdsm::LoopStrings::Census c = piano.player->piano().strings().census();
  if (c.asleep > 0) state.SkipWithError("strings have fallen asleep");
  state.counters["pressed"] = c.pressed;
  state.counters["own"] = c.own;
  state.counters["ns_per_sample"] =
      benchmark::Counter(static_cast<double>(state.iterations()) * kCall * 1e-9,
                         benchmark::Counter::kIsRate | benchmark::Counter::kInvert);
}
BENCHMARK(BM_FullPiano)->ArgsProduct({{0, 64, 127}, {1, 4}})->Unit(benchmark::kMicrosecond)->UseRealTime();

}  // namespace
