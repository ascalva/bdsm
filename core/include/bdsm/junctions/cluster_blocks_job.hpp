#pragma once
// -- Junctions / ClusterBlocksJob: strings and bridge in blocks, shared by several threads ------------------
// OBJECT:    a job that carries a cluster in blocks (cluster_blocks.hpp) through a stretch of samples: at
//            each block's start its strings are visited by whichever threads are there, a piece at a time;
//            in every sample its struck keys are shared out, a key at a time; and one thread solves the
//            bridge in between.
// INVARIANT: the bits are those of ClusterBlocks::run(), however many threads there are, whoever takes which
//            piece or key, and wherever a stretch is cut: a visit writes its own strings and its own sums, a
//            key its own hammer and strings, and all that is added up over pieces or keys is added up by one
//            thread, in their order; a job begins and ends with the blocks in the state in which run() leaves
//            them; nothing in it allocates, locks or calls the system (BDSM_NONBLOCKING).
// ENFORCED:  test: test_piano_jobs.cpp (two pianos in lockstep, one alone and one shared, bit for bit, at up
//            to eight threads that come and go); structural (ClusterBlocks::visit()'s contract; what is
//            added up is added up by the driver); static: BDSM_NONBLOCKING, by -Werror=function-effects in
//            the tests wherever the compiler has it.
// SEE:       cluster_blocks.hpp (the step, its pieces, and what a visit is); block_key.hpp (a struck key, and
//            why it is solved by itself); rt/job.hpp (the protocol: driver, phases, claims, trailing units);
//            ADR-0017 5 (what the threads should bring); ADR-0003 5.2.
//
// What can be shared. A block of B samples has two kinds of work. The strings' is large and falls due once,
// at the block's start: the visits, some nine tenths of a quiet piano. The bridge's is small, but it comes
// sample by sample, and each sample needs the one before. A struck key lies between: its small steps need the
// bridge's move of the last sample, and the bridge needs its push. But no struck key needs another one
// (ADR-0016), so within a sample they can be shared out.
//
// Who does what:
//
//   sample m of a block      the driver (the audio thread)           any thread, the driver too
//   m = 0, a block is over                                           the struck keys take the last block into
//                                                                    their strings, a key at a time
//                            strings change places (thrown, caught)
//                                                                    the pieces' visits, a piece at a time
//                            the rows' sums
//   every m                                                          the struck keys: the bridge's last move,
//                                                                    then the small steps of this sample
//                            what the keys push; the bridge
//                            what the outputs need, copied           the outputs, behind it, one thread for
//                                                                    the whole job
//   the job's last                                                   the struck keys: the bridge's last move
//
// Each entry on the right is a phase: the driver opens it, everybody claims its units, and the driver goes on
// when all of them are done (rt/job.hpp). A phase costs some tenths of a microsecond, so a single struck key
// is not worth one, and the driver takes it along.
//
// The moves come late, and nobody notices. After a sample run() gives the bridge's move to every struck key
// at once. Here a key takes it with its next work, one sample later, and only then needs it: its small steps
// come after it. So two walks over the keys become one, and a sample has one phase. What may be asked of a
// key in between, whether its hammer can be caught, does not depend on that move.
//
// The pieces' order. Each thread tries its own share first, the pieces dealt out longest first, each to the
// thread with the least so far; what somebody is late for, the others take. So a string's numbers stay in the
// cache of the core that had them in the last block.
//
// Not here: an audited stretch, or one in which somebody records a key or an energy (whoever plays runs it on
// one thread, with the same bits); the board's modes, which the driver takes along (the live board has a
// group of its own for them).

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
/// bind to an executor off the audio thread; then run() for each stretch on the audio thread, inside the
/// executor's block. It must outlive its binding, and the blocks it.
template <class T, class Body, int B>
class ClusterBlocksJob {
 public:
  using Blocks = ClusterBlocks<T, Body, B>;
  /// The struck keys go in at most so many shares: twice the threads that a piano will have, so that keys of
  /// different cost even out.
  static constexpr int kMostShares = 8;

  // =========================================================================================================
  // Plan time
  // =========================================================================================================

  /// Arena bytes for a job over at most `strings` strings, shared by at most `participants` threads.
  static std::size_t required_bytes(int strings, int participants) noexcept {
    const auto n = std::max(static_cast<std::size_t>(strings), kShares);
    rt::JobPlan::Shape s;
    s.clusters = s.subblocks = 1;
    s.tables = s.phases = kKinds;
    s.units = n + kKeyUnits;
    s.max_table_units = n;
    s.max_participants = participants;
    const auto p = static_cast<std::size_t>(participants);
    return rt::JobPlan::required_bytes(s) + Arena::bytes_for<rt::UnitSpec>(n) +
           2 * Arena::bytes_for<double>(n + p) + 3 * Arena::bytes_for<std::uint32_t>(n + p + 1);
  }

  /// The plan for `blocks`, which is ready(). not_ready if it is not; out_of_memory for an arena too small.
  Status init(Arena& arena, Blocks& blocks, int participants) noexcept {
    plan_.reset();
    if (!blocks.ready()) return Status::not_ready;
    blocks_ = &blocks;
    // The units' rows are only their numbers: what a unit writes is its piece's, or its keys'.
    const auto pieces = static_cast<std::size_t>(blocks.pieces_);
    const std::span<rt::UnitSpec> units = arena.alloc<rt::UnitSpec>(std::max(pieces, kShares));
    if (arena.failed()) return Status::out_of_memory;
    for (std::size_t u = 0; u < units.size(); ++u)
      units[u] = {static_cast<std::uint32_t>(u), static_cast<std::uint32_t>(u + 1)};
    // A phase has a fixed number of units. So there is one kind for the pieces, and one for each number of
    // shares that the struck keys may go in.
    rt::TableSpec tables[kKinds];
    rt::PhaseSpec phases[kKinds];
    tables[kVisits] = {rt::ClaimScope::phase, units.first(pieces)};
    phases[kVisits] = {kVisits, &ClusterBlocksJob::visit, this, rt::PhaseRole::claims};
    for (std::uint32_t k = 1; k < kKinds; ++k) {
      tables[k] = {rt::ClaimScope::phase, units.first(k + 1)};
      phases[k] = {k, &ClusterBlocksJob::work_on_share, this, rt::PhaseRole::claims};
    }
    rt::ClusterSpec cluster;
    cluster.step = &ClusterBlocksJob::step;
    cluster.ctx = this;
    cluster.rows = static_cast<std::uint32_t>(units.size());
    cluster.max_phases_per_sample = 4;
    cluster.tables = tables;
    cluster.phases = phases;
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
  /// Off the audio thread, as the next two: the executor that the jobs run on, its threads waiting as Wait
  /// says. Refused as rt::JobPlan::bind refuses.
  template <rt::WaitPolicy Wait>
  Status bind(rt::Executor& executor) noexcept {
    return plan_.template bind<Wait>(executor);
  }
  /// No executor any more, once its workers have left the last job.
  void unbind() noexcept { plan_.unbind(); }
  /// The same, and the plan forgotten: the arena that it stands in may go.
  void reset() noexcept { plan_.reset(); }
  /// Whether it has one.
  [[nodiscard]] bool bound() const noexcept BDSM_NONBLOCKING { return plan_.bound(); }

  // =========================================================================================================
  // The audio path
  // =========================================================================================================

  /// The next `samples` samples, as many as rt::JobPlan takes, as one job of at most `participants` threads
  /// from `sample_time` on; a block may be under way at either end. hooks.capture(s) follows sample s on the
  /// thread that solves the bridge: it copies what the outputs need of the sample, and may ask and catch the
  /// hammers. hooks.trail(s) makes the outputs behind it, sample after sample, on whichever thread takes that
  /// on. Only while the blocks are inside(). Refused as rt::JobPlan::run refuses: nothing has run.
  template <class Hooks>
  Status run(int samples, int participants, std::uint64_t sample_time,
             Hooks& hooks) noexcept BDSM_NONBLOCKING {
    hooks_ = &hooks;
    capture_ = [](void* h, int s) noexcept BDSM_NONBLOCKING { static_cast<Hooks*>(h)->capture(s); };
    trail_ = [](void* h, int s) noexcept BDSM_NONBLOCKING { static_cast<Hooks*>(h)->trail(s); };
    samples_ = samples;
    alone_ = participants == 1;
    return plan_.run(samples, participants, sample_time);
  }

 private:
  static constexpr auto kShares = static_cast<std::size_t>(kMostShares);
  static constexpr std::uint32_t kVisits = 0;           ///< the phase of the pieces' visits
  static constexpr std::uint32_t kKinds = kMostShares;  ///< and for 2 .. kMostShares shares one each
  static constexpr std::size_t kKeyUnits = kShares * (kShares + 1) / 2 - 1;  ///< the units of all of those

  /// What a phase over the struck keys does with each.
  enum class Work : std::uint8_t {
    close,   ///< a block is over: into its strings
    step,    ///< the small steps of the coming sample; at a block's start it opens it first
    finish,  ///< the job is over: only what is due from the last sample
  };
  /// Where the driver goes on in its sample.
  enum class Part : std::uint8_t { close, change, rows, keys, bridge, leave };

  // =========================================================================================================
  // The units
  // =========================================================================================================

  /// One piece: the last block into its strings, the next one's head (ClusterBlocks::visit).
  static void visit(void* ctx, std::uint32_t piece, int /*participant*/) noexcept BDSM_NONBLOCKING {
    static_cast<ClusterBlocksJob*>(ctx)->blocks_->visit(static_cast<int>(piece));
  }
  /// One share of the struck keys: every shares_-th of them, from its own number on. (High keys cost more,
  /// because they take smaller steps; so each share gets high and low ones.)
  static void work_on_share(void* ctx, std::uint32_t share, int /*participant*/) noexcept BDSM_NONBLOCKING {
    auto& job = *static_cast<ClusterBlocksJob*>(ctx);
    for (int i = static_cast<int>(share); i < job.blocks_->spines_; i += job.shares_) job.work_on(i);
  }
  /// The i-th struck key's part. Its last move of the bridge first, if it has not had that yet.
  void work_on(int i) noexcept BDSM_NONBLOCKING {
    Blocks& b = *blocks_;
    auto& key = b.key_[Blocks::at(b.spine_[Blocks::at(i)])];
    const int m = b.m_;  // how many samples of the block are done
    if (owes_) b.move_key(key, m - 1);
    if (work_ == Work::close) b.close_key(key);
    if (work_ != Work::step) return;
    b.open_key(key);  // nothing if it is open
    b.template step_key<false>(key, m);
  }
  /// The outputs of a sample whose bridge is done.
  static void trail(void* ctx, int sample, int /*participant*/) noexcept BDSM_NONBLOCKING {
    auto& job = *static_cast<ClusterBlocksJob*>(ctx);
    job.trail_(job.hooks_, sample);
  }

  // =========================================================================================================
  // The driver
  // =========================================================================================================

  /// The overview's table, from one phase to the next. (The protocol calls it anew after every phase, and
  /// counts the calls of a sample; part_ says the same in words.)
  static int step(void* ctx, int sample, int stage, int /*participant*/) noexcept BDSM_NONBLOCKING {
    auto& job = *static_cast<ClusterBlocksJob*>(ctx);
    if (stage == 0) job.part_ = job.blocks_->m_ % B == 0 ? Part::close : Part::keys;
    return job.go_on(sample);
  }
  /// From part_ on, up to the next phase that is worth opening, whose kind it returns, or to the sample's
  /// end.
  int go_on(int sample) noexcept BDSM_NONBLOCKING {
    Blocks& b = *blocks_;
    int phase = 0;
    switch (part_) {
      case Part::close:
        part_ = Part::change;
        if (b.m_ == B && share_out(Work::close, phase)) return phase;
        [[fallthrough]];
      case Part::change:
        owes_ = false;
        b.change_places();
        part_ = Part::rows;
        return kVisits;
      case Part::rows:
        b.open_rows();
        [[fallthrough]];
      case Part::keys:
        part_ = Part::bridge;
        if (share_out(Work::step, phase)) return phase;
        [[fallthrough]];
      case Part::bridge:
        if (b.m_ % Body::kSamples == 0) b.next_of_body();
        b.bridge(b.m_);
        ++b.m_;
        owes_ = true;
        capture_(hooks_, sample);
        if (sample + 1 < samples_) return rt::kSampleEnd;
        part_ = Part::leave;
        if (share_out(Work::finish, phase)) return phase;
        [[fallthrough]];
      case Part::leave:
        owes_ = false;
    }
    return rt::kSampleEnd;
  }
  /// `work` on every struck key: true if that is a phase to be opened, `phase` then its kind; false if it is
  /// done, because there are too few keys or too few threads to share them.
  bool share_out(Work work, int& phase) noexcept BDSM_NONBLOCKING {
    work_ = work;
    const int struck = blocks_->spines_;
    if (struck < 2 || alone_) {
      for (int i = 0; i < struck; ++i) work_on(i);
      return false;
    }
    shares_ = std::min(struck, kMostShares);
    phase = shares_ - 1;  // the kind of 2 shares is 1
    return true;
  }

  // =========================================================================================================
  // Which piece is whose
  // =========================================================================================================

  /// For each number of threads which of them tries which piece first: the longest pieces dealt out one after
  /// the other, each to the thread with the least so far.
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
      double c = 0.0;  // in partials; a string costs some 20 of them besides its own
      for (const auto& m : blocks_->in_piece(static_cast<int>(u))) c += m.own->bank().modes() + 20.0;
      cost[u] = c;
    }
    const std::span<std::uint32_t> sorted = order.first(n);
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
      if (const Status s = plan_.set_preference(0, kVisits, static_cast<int>(p), sorted, starts.first(p + 1));
          s != Status::ok)
        return s;
    }
    return Status::ok;
  }

  using HookFn = void (*)(void* hooks, int sample) noexcept BDSM_NONBLOCKING;
  Blocks* blocks_ = nullptr;  ///< what it carries on
  rt::JobPlan plan_;
  // Of the job under way: written by the caller before it, or by the driver between two phases.
  void* hooks_ = nullptr;     ///< run()'s, and its two functions
  HookFn capture_ = nullptr;  ///< ... after a sample
  HookFn trail_ = nullptr;    ///< ... behind it
  int samples_ = 0;           ///< the job's length
  int shares_ = 1;            ///< in how many shares the struck keys go in the present phase
  bool alone_ = true;         ///< one thread: no phase is worth opening
  bool owes_ = false;         ///< the struck keys have not had the bridge's last move yet
  Work work_ = Work::step;    ///< what the present phase does with them
  Part part_ = Part::close;   ///< where the driver goes on
};

}  // namespace bdsm
