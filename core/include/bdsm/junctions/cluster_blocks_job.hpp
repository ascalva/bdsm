#pragma once
// -- Junctions / ClusterBlocksJob: strings in blocks, visited by several threads ----------------------------
// OBJECT:    a job that carries a cluster in blocks (cluster_blocks.hpp) through a control tick: at each
//            block's start its strings are visited by whichever threads are there, a piece at a time; then
//            one thread takes the bridge through the block's samples.
// INVARIANT: the bits are ClusterBlocks::run()'s, whoever visits which piece and however many threads there
//            are: a visit writes only its own strings and its own sums, and the sums are added up in the
//            order of the pieces, on one thread; a job runs whole blocks and never crosses a control tick;
//            nothing in it allocates, locks or calls the system (BDSM_NONBLOCKING).
// ENFORCED:  test: test_cluster_blocks_job.cpp; structural (ClusterBlocks::visit()'s contract; the driver
//            runs gather() alone); static: BDSM_NONBLOCKING, by -Werror=function-effects in the tests.
// SEE:       cluster_blocks.hpp (the step, its pieces and what a visit is); rt/job.hpp (the protocol: driver,
//            phases, claims); ADR-0017 5 (the threads); ADR-0003 5.2.
//
// Prototype (2026-12-25), to be written out once ADR-0017's step 5 is on main.
//
//   sample m of a block   the driver (the audio thread)              any thread
//   m = 0                 opens the strings' phase                   claims pieces and visits them
//                         adds the pieces' sums up, row by row       (waits for the next phase)
//   m = 0 .. B - 1        the bridge's sample; what the outputs      the outputs of a sample, behind it
//                         need of it is copied (capture)             (trail), one thread for the whole job

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>

#include "bdsm/config.hpp"
#include "bdsm/junctions/cluster_blocks.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/rt/executor.hpp"
#include "bdsm/rt/job.hpp"
#include "bdsm/rt/sync.hpp"

namespace bdsm {

/// The job over a ClusterBlocks (the overview). Life cycle: init at plan time, after the blocks' own init;
/// bind to an executor off the audio thread; then run() per control tick on the audio thread, inside the
/// executor's block.
template <class T, class Body, int B>
class ClusterBlocksJob {
 public:
  using Blocks = ClusterBlocks<T, Body, B>;

  /// Arena bytes for a job over at most `strings` strings, shared by at most `participants` threads.
  static std::size_t required_bytes(int strings, int participants) noexcept {
    const auto n = static_cast<std::size_t>(strings);
    rt::JobPlan::Shape s;
    s.clusters = s.tables = s.phases = 1;
    s.units = s.max_table_units = n;
    s.subblocks = 1;
    s.max_participants = participants;
    const auto p = static_cast<std::size_t>(participants);
    return rt::JobPlan::required_bytes(s) + Arena::bytes_for<rt::UnitSpec>(n) +
           2 * Arena::bytes_for<double>(n + p) + 3 * Arena::bytes_for<std::uint32_t>(n + p + 1);
  }

  /// The plan for `blocks`, which is ready(). Plan time.
  Status init(Arena& arena, Blocks& blocks, int participants) noexcept {
    plan_.reset();
    if (!blocks.ready()) return Status::not_ready;
    blocks_ = &blocks;
    const auto n = static_cast<std::size_t>(blocks.pieces_);
    const std::span<rt::UnitSpec> units = arena.alloc<rt::UnitSpec>(n);
    if (arena.failed()) return Status::out_of_memory;
    for (std::size_t u = 0; u < n; ++u)
      units[u] = {static_cast<std::uint32_t>(u), static_cast<std::uint32_t>(u + 1)};
    const rt::TableSpec table{rt::ClaimScope::phase, units};
    const rt::PhaseSpec phase{0, &ClusterBlocksJob::visit, this, rt::PhaseRole::claims};
    rt::ClusterSpec cluster;
    cluster.step = &ClusterBlocksJob::step;
    cluster.ctx = this;
    cluster.rows = static_cast<std::uint32_t>(n);
    cluster.max_phases_per_sample = 1;
    cluster.tables = {&table, 1};
    cluster.phases = {&phase, 1};
    rt::SubBlockSpec outputs;
    outputs.kind = rt::SubBlockKind::trailing;
    outputs.cluster = 0;
    outputs.trail = &ClusterBlocksJob::trail;
    outputs.ctx = this;
    rt::JobSpec spec;
    spec.max_participants = participants;
    spec.clusters = {&cluster, 1};
    spec.subblocks = {&outputs, 1};
    if (const Status s = plan_.init(arena, spec); s != Status::ok) return s;
    return prefer(arena, participants);
  }
  /// Off the audio thread: the executor the jobs run on.
  template <rt::WaitPolicy Wait>
  Status bind(rt::Executor& executor) noexcept {
    return plan_.template bind<Wait>(executor);
  }
  void unbind() noexcept { plan_.unbind(); }
  void reset() noexcept { plan_.reset(); }
  [[nodiscard]] bool bound() const noexcept BDSM_NONBLOCKING { return plan_.bound(); }

  /// The next `samples` samples, whole blocks, as one job of at most `participants` threads from
  /// `sample_time` on. hooks.capture(s) follows sample s on the thread that solves the bridge, and copies
  /// what the outputs need of it; hooks.trail(s) makes them behind it, sample after sample, on whichever
  /// thread takes that on. Only while the blocks are inside(). Refused as rt::JobPlan::run refuses: nothing
  /// has run.
  template <class Hooks>
  Status run(int samples, int participants, std::uint64_t sample_time,
             Hooks& hooks) noexcept BDSM_NONBLOCKING {
    hooks_ = &hooks;
    capture_ = [](void* h, int s) noexcept BDSM_NONBLOCKING { static_cast<Hooks*>(h)->capture(s); };
    trail_ = [](void* h, int s) noexcept BDSM_NONBLOCKING { static_cast<Hooks*>(h)->trail(s); };
    return plan_.run(samples, participants, sample_time);
  }

 private:
  /// Which thread tries which piece first: the longest pieces dealt out one after the other, each to the
  /// thread with the least so far, so that each has its share without looking at the others'.
  Status prefer(Arena& arena, int participants) noexcept {
    const auto n = static_cast<std::size_t>(blocks_->pieces_);
    const auto most = static_cast<std::size_t>(participants);
    const std::span<double> cost = arena.alloc<double>(n + most);
    const std::span<double> load = arena.alloc<double>(n + most);
    const std::span<std::uint32_t> order = arena.alloc<std::uint32_t>(n + most + 1);
    const std::span<std::uint32_t> owner = arena.alloc<std::uint32_t>(n + most + 1);
    const std::span<std::uint32_t> starts = arena.alloc<std::uint32_t>(n + most + 1);
    if (arena.failed()) return Status::out_of_memory;
    for (std::size_t u = 0; u < n; ++u) {
      double c = 0.0;
      for (const auto& m : blocks_->in_piece(static_cast<int>(u))) c += m.own->bank().modes() + 20.0;
      cost[u] = c;
    }
    std::span<std::uint32_t> sorted = order.first(n);
    for (std::size_t p = 1; p <= most; ++p) {
      for (std::size_t u = 0; u < n; ++u) sorted[u] = static_cast<std::uint32_t>(u);
      std::sort(sorted.begin(), sorted.end(), [&](std::uint32_t a, std::uint32_t b) {
        return cost[a] != cost[b] ? cost[a] > cost[b] : a < b;
      });
      for (std::size_t i = 0; i < p; ++i) load[i] = 0.0;
      for (std::size_t k = 0; k < n; ++k) {
        std::size_t least = 0;
        for (std::size_t i = 1; i < p; ++i)
          if (load[i] < load[least]) least = i;
        owner[sorted[k]] = static_cast<std::uint32_t>(least);
        load[least] += cost[sorted[k]];
      }
      // Each share in the pieces' order, which is their order in memory.
      std::size_t at = 0;
      for (std::size_t i = 0; i < p; ++i) {
        starts[i] = static_cast<std::uint32_t>(at);
        for (std::size_t u = 0; u < n; ++u)
          if (owner[u] == i) sorted[at++] = static_cast<std::uint32_t>(u);
      }
      starts[p] = static_cast<std::uint32_t>(at);
      if (const Status s = plan_.set_preference(0, 0, static_cast<int>(p), sorted, starts.first(p + 1));
          s != Status::ok)
        return s;
    }
    return Status::ok;
  }

  static void visit(void* ctx, std::uint32_t piece, int /*participant*/) noexcept BDSM_NONBLOCKING {
    static_cast<ClusterBlocksJob*>(ctx)->blocks_->visit(static_cast<int>(piece));
  }
  static int step(void* ctx, int sample, int stage, int /*participant*/) noexcept BDSM_NONBLOCKING {
    auto& job = *static_cast<ClusterBlocksJob*>(ctx);
    Blocks& b = *job.blocks_;
    const int m = sample % B;
    if (m == 0) {
      if (stage == 0) return 0;
      b.pending_ = false;
      b.gather(b.piece_pushes_, b.pushes_);
    }
    if (m % Body::kSamples == 0) b.template next_of_body<false>();
    b.template sample<false>(m);
    job.capture_(job.hooks_, sample);
    if (m == B - 1) b.pending_ = true;
    return rt::kSampleEnd;
  }

  static void trail(void* ctx, int sample, int /*participant*/) noexcept BDSM_NONBLOCKING {
    auto& job = *static_cast<ClusterBlocksJob*>(ctx);
    job.trail_(job.hooks_, sample);
  }

  using HookFn = void (*)(void* hooks, int sample) noexcept BDSM_NONBLOCKING;
  Blocks* blocks_ = nullptr;
  void* hooks_ = nullptr;     ///< run()'s, for the length of the job
  HookFn capture_ = nullptr;  ///< and their two functions
  HookFn trail_ = nullptr;
  rt::JobPlan plan_;
};

}  // namespace bdsm
