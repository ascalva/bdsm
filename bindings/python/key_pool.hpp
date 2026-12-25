#pragma once
// -- bdsmcore / KeyPool: the threads that one Python key renders on -----------------------------------------
// OBJECT:    KeyPool, a key's own pool of worker threads (pools/: OfflinePool) when it was made with threads
//            above 1, and nothing when it was not; render(), which steps a render through the pool in blocks;
//            PoolStats, what the pool has done, for tests and reports; the helpers that give a key's spec its
//            participant bound before init().
// INVARIANT: threads never changes a result: a render's samples and telemetry are the same bits at every
//            count (the engine's jobs give the serial step's: ADR-0003 9.1) and for every length of block; at
//            threads = 1 there is no pool, no thread is made and the key steps as a key without one always
//            did; in a child of fork() the pool of a key made before the fork has no workers, and the key
//            renders on its caller alone, with the same bits; no thread but the caller's touches a Python
//            object, and the caller holds the key's lock and not the GIL.
// ENFORCED:  test: test_bdsmcore_bindings.py's thread tests (the bits at 1, 2, 4 and 8 threads, the pools'
//            workers joining and working, two Python threads on one key and on two, other Python threads
//            running meanwhile, the caller's quality of service on macOS, and the forks) and test_render.py's
//            (bdsmrender's files at --threads 1, 2, 4 and 8); test_bdsmcore_links.py (bdsmcore links
//            bdsm::pools, never the audio frameworks' workgroups); in C++, T21 holds the jobs themselves to
//            the serial step (tests/cpp/t21); review: a render whose last block ends at the largest int.
// SEE:       ADR-0003 5.7 (bdsmrender and bdsmcore), 5.2 (the offline pool parks inside a block); the P6
// plan's
//            P6.6; pools/include/bdsm/pools/block_pool.hpp (OfflinePool), thread_class.hpp (the QoS scope);
//            fork_lock.hpp (the key's lock); bdsmcore.cpp (the keys).
//
// One pool per key. Python renders separate keys on parallel threads of its own, and a pool has one caller at
// a time (rule R11), so a pool the keys shared would make them wait for one another. A key's lock already
// keeps one caller at a time inside the key, and so inside its pool. The workers sleep whenever the key is
// not rendering; they exist for as long as it does.
//
// The pool is the non-real-time one. A render has no deadline: its workers are ordinary threads, which park
// when they have waited long, so that a render on more threads than there are cores still ends. While it
// runs, the calling thread's quality of service is raised to user-interactive, the workers' own, and put back
// afterwards: a script started in the background would otherwise be scheduled below the workers that wait for
// it (ADR-0003 5.6). Linux has no such classes, and nothing is raised there.
//
// Blocks. The executor's contract has the caller open a block before the jobs and close it after them; the
// workers wake for a block and may rest between two. A plug-in's blocks are its host's. A render has none, so
// render() cuts it into blocks of kBlockSamples. A block's end ends a job, so where the cuts fall decides how
// long the jobs are; no bit depends on that, since a job of any length gives the serial step's (T21).

#include <algorithm>
#include <array>
#include <cstdint>
#include <memory>
#include <stdexcept>
#include <string>

#include "bdsm/assemblies/bridge_key.hpp"
#include "bdsm/assemblies/string_key.hpp"
#include "bdsm/config.hpp"
#include "bdsm/pools/block_pool.hpp"
#include "bdsm/pools/thread_class.hpp"

namespace bdsmcore {

// ===========================================================================================================
// The participant bound of a key's spec
// ===========================================================================================================
// A key's cluster is sized for its participants at init(), so the bound must stand in the spec before. One
// helper per spec: where the engine moves the field, only these change.

/// At most `threads` participants for the key `spec` describes.
inline void set_max_participants(bdsm::StringKeySpec& spec, int threads) noexcept {
  spec.max_participants = threads;
}
/// The same for a key on the two-axis bridge, whose cluster takes the bound from its string key's spec.
inline void set_max_participants(bdsm::BridgeKeySpec& spec, int threads) noexcept {
  set_max_participants(spec.key, threads);
}

// ===========================================================================================================
// A block's part of a render's telemetry
// ===========================================================================================================
// process() writes sample k of its call at index k of every pointer it was given, so a render in blocks hands
// each block the pointers moved to its first sample.

/// `p` moved by `first` elements; null stays null (nothing recorded there).
template <class V>
[[nodiscard]] V* moved_to(V* p, int first) noexcept {
  return p != nullptr ? p + first : nullptr;
}

/// `tel` for the block whose first sample is the render's sample `first`: every pointer moved.
[[nodiscard]] inline bdsm::KeyTelemetry from_sample(const bdsm::KeyTelemetry& tel, int first) noexcept {
  static_assert(sizeof(bdsm::KeyTelemetry) == 9 * sizeof(void*), "a pointer more or less: move it below");
  bdsm::KeyTelemetry t;
  t.force = moved_to(tel.force, first);
  t.compression = moved_to(tel.compression, first);
  t.hammer_velocity = moved_to(tel.hammer_velocity, first);
  t.iterations = moved_to(tel.iterations, first);
  t.board_velocity = moved_to(tel.board_velocity, first);
  t.bridge_force = moved_to(tel.bridge_force, first);
  t.pickup = moved_to(tel.pickup, first);
  t.energy = moved_to(tel.energy, first);
  t.balance_error = moved_to(tel.balance_error, first);
  return t;
}
/// The same for the key on the two-axis bridge. The drive buffer stays as it is: it counts its own frames,
/// one per sample, on from where the last call ended.
[[nodiscard]] inline bdsm::BridgeKeyTelemetry from_sample(const bdsm::BridgeKeyTelemetry& tel,
                                                          int first) noexcept {
  static_assert(sizeof(bdsm::BridgeKeyTelemetry) == 13 * sizeof(void*),
                "a pointer more or less: move it below");
  bdsm::BridgeKeyTelemetry t;
  t.vertical = moved_to(tel.vertical, first);
  t.horizontal = moved_to(tel.horizontal, first);
  t.volume = moved_to(tel.volume, first);
  t.force = moved_to(tel.force, first);
  t.energy = moved_to(tel.energy, first);
  t.balance_error = moved_to(tel.balance_error, first);
  t.high_band = moved_to(tel.high_band, first);
  t.drive = tel.drive;
  for (int m = 0; m < 2; ++m) {
    t.radiation[m] = moved_to(tel.radiation[m], first);
    t.fdn[m] = moved_to(tel.fdn[m], first);
  }
  t.fdn_energy = moved_to(tel.fdn_energy, first);
  return t;
}

// ===========================================================================================================
// KeyPool
// ===========================================================================================================

/// What a key's pool has done since the key was made (KeyPool::stats).
struct PoolStats {
  int threads = 1;           ///< the threads a render uses now, the caller's among them
  std::uint64_t blocks = 0;  ///< the blocks rendered through it
  std::uint64_t joins = 0;   ///< the workers' arrivals, summed over the blocks
  /// The units of work each thread began (0: the caller); a unit is a piece of one sample's step.
  std::array<std::uint64_t, bdsm::pools::OfflinePool::kMaxParticipants> units{};
};

/// A key's pool (the overview). Declare it before the key, so that it outlives the key bound to it. Not
/// copyable. The constructor and start() while the key is made, every other call under its lock.
class KeyPool {
 public:
  using Pool = bdsm::pools::OfflinePool;
  /// The samples of a block: 21 ms at 48 kHz, long beside a worker's wake (some microseconds), and short
  /// enough that a worker the system took away misses little.
  static constexpr int kBlockSamples = 1024;

  /// A pool of `threads` threads, the caller's among them, with no worker made yet (start()). Throws
  /// std::invalid_argument outside 1 .. kMaxParticipants (64).
  explicit KeyPool(int threads) : threads_(threads) {
    if (threads < 1 || threads > Pool::kMaxParticipants)
      throw std::invalid_argument("threads must be 1.." + std::to_string(Pool::kMaxParticipants) + ", got " +
                                  std::to_string(threads));
  }

  /// Makes the workers and binds `key` (ready, its bound at least the threads: set_max_participants) to
  /// them. At one thread it does nothing: the key stays unbound. Throws std::runtime_error where the system
  /// refuses a thread or the key the pool.
  template <class Key>
  void start(Key& key) {
    if (threads_ == 1) return;
    pool_ = std::make_unique<Pool>(threads_);
    check(pool_->start(bdsm::pools::WorkerSetup{}, threads_ - 1), "the key's threads");
    check(key.template bind_executor<Pool::Wait>(*pool_), "the key's jobs");
  }

  /// The threads a render uses: the constructor's, or 1 in a child of fork() for a key made before it, whose
  /// workers stayed in the parent.
  [[nodiscard]] int threads() const noexcept { return pool_ != nullptr && !pool_->dead() ? threads_ : 1; }

  /// Renders n samples by calls of step(first, count), which renders the samples first .. first + count - 1
  /// of the n and returns the status of the key's last job (ok for a key without a pool): one call for all of
  /// them without a pool, else one per block, in order, all on the calling thread. Throws std::runtime_error
  /// where the pool refused a block or the key a job (neither happens to a key bound by start()): the key has
  /// then rendered up to that block, or to the end of the block with that job, whose rest it steps serially.
  template <class Step>
  void render(int n, Step&& step) {
    if (pool_ == nullptr) {
      (void)step(0, n);
      return;
    }
    const bdsm::pools::ScopedInteractiveQos qos;
    for (int first = 0; first < n;) {
      const int samples = std::min(kBlockSamples, n - first);
      check(pool_->begin_block(++blocks_, threads_), "the key's block");
      const bdsm::Status ran = step(first, samples);
      pool_->end_block();
      count(pool_->last_block());
      check(ran, "a job of the key");
      first += samples;  // to n at most: a whole block past it could pass an int's end
    }
  }

  /// What the pool has done so far (all zero without one).
  [[nodiscard]] PoolStats stats() const noexcept {
    PoolStats s = stats_;
    s.threads = threads();
    s.blocks = blocks_;
    return s;
  }

 private:
  /// Throws std::runtime_error naming `what` unless s is ok.
  static void check(bdsm::Status s, const char* what) {
    if (s != bdsm::Status::ok) throw std::runtime_error(std::string(what) + ": " + bdsm::to_string(s));
  }
  /// Adds a closed block's arrivals and units.
  void count(const bdsm::pools::BlockStats& block) noexcept {
    stats_.joins += static_cast<std::uint64_t>(block.joined);
    for (std::size_t p = 0; p < static_cast<std::size_t>(threads_); ++p) stats_.units[p] += block.units[p];
  }

  int threads_;                 ///< the constructor's
  std::unique_ptr<Pool> pool_;  ///< null at one thread, and until start()
  std::uint64_t blocks_ = 0;    ///< the blocks opened: the last one's id
  PoolStats stats_;             ///< the joins and units, summed
};

}  // namespace bdsmcore
