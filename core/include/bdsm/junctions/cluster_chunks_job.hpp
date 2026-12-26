#pragma once
// -- Junctions / ClusterChunksJob: strings in blocks on a body that solves, shared by several threads -------
// OBJECT:    a job that carries a cluster in blocks (cluster_blocks.hpp) through a stretch of samples on a
//            body that finds its motion itself, such as the live board: the strings' visits at a block's
//            start, the rows' work of every sample in chunks of keys, and what the body's solutions do later
//            are shared among the threads; only the solution itself is one thread's.
// INVARIANT: the bits are those of ClusterBlocks::run(), however many threads there are, whoever takes which
//            unit, and wherever a stretch is cut: a chunk writes its own rows and its struck keys, a visit
//            its own strings and sums, a piece of the later sums its own numbers, and each number gets its
//            parts in the samples' order; a job begins and ends with the blocks in the state in which run()
//            leaves them; nothing in it allocates, locks or calls the system (BDSM_NONBLOCKING).
// ENFORCED:  test: test_piano_live.cpp (two pianos in lockstep, one alone and one shared, bit for bit, at up
//            to eight threads that come and go, and in every order in which two threads can share the samples
//            about a block's edge); structural (what each function of the body writes: live_body.hpp);
//            static: BDSM_NONBLOCKING, by -Werror=function-effects in the tests wherever the compiler has it.
// SEE:       cluster_blocks.hpp (the step; "A body that solves"); assemblies/live_body.hpp (that body, its
//            chunks, and which of its functions may run beside which); cluster_blocks_job.hpp (the job for a
//            body whose rows are solved in the cluster); rt/job.hpp (the protocol: driver, phases, claims,
//            trailing units); rt/ahead_job.hpp (the body's own threads, beside this job); ADR-0012 6.2.
//
// Why another job. With the simplified board a sample's work on the bridge is 1 us, one thread does it, and
// only the struck keys are worth sharing. With the live board it is 20 us, more than the 17.2 that a sample
// may take. But nearly all of it goes by the strings' ends, key by key, and can be shared:
//
//   the ends       from the solution of sample k to the next one's inputs: the forces, the rows' motion, the
//                  struck keys, and then at once R of sample k + 1, a chunk of eight keys at a time
//   the solution   y, z and f in the body's own rows (live_body.hpp): 3.5 us, one thread's
//   later          what the forces of a sample do in the ones after it, by tables: 8 to 15 us
//
// So a sample is two phases, and the later sums fill up whatever room there is beside them:
//
//   phase        a unit                                    beside them, as further units
//   ends         a chunk: end of sample k,                 what the forces of k do in k + 1 (soon)
//                then the beginning of k + 1
//   solution     the solution of k + 1, the driver's       what the forces of k do later (later)
//
// Both kinds of sums are due just when the phase after theirs begins. At a block's edge there is one phase
// more, the strings' visits, and the ends come in two halves, before it and after it:
//
//   ... solution of 15 | ends of 15 | visits | beginnings of 0 | solution of 0 | ends of 0, beginnings of 1
//   ...
// The struck keys take the block that is over into their strings along with the ends of its last sample, if
// the job goes on to the next block. Where it stops there, that is left to whoever goes on, as after run().
//
// A hammer is caught before its sample's ends, not after them: the ends go straight on to the next sample's
// small steps, and there a caught hammer must be at rest already. It is no other catch. A sample's small
// steps have brought hammer and felts to where they are at its end, and the bridge's move, which only comes
// then, reaches them in the next sample (ADR-0016).
//
// The body's own threads. The passes over its modes run beside all this in another group of threads
// (assemblies/live_pass.hpp). The driver meets them once in four samples: it asks for the pass of the coming
// block before the phase that reads it (turn), and lets the next passes begin when the forces that they take
// in are all known, one phase later (open_ahead).
//
// Units of about one length. A chunk is 48 rows. The strings are visited some kUnitPartials partials at a
// time, neighbours together: one string to a unit would be 472 claims. Who tries which unit first is dealt
// out by cost, chunks and strings of one key as far as possible to the same thread in every sample, so that
// their numbers stay in its cache.
//
// What it costs (the piano's 236 strings on the live board of record, four threads for the strings and four
// for the board, us a sample, Apple M2 Pro beside other programs, 2026-12-25): the visits 2.6 with the pedal
// down and 6.4 with the dampers down, the ends 3.2, the solution 4.2, waiting for a pass 1.5; together 11.7
// and 15.6. On one thread, the passes included, 60 and 78.
//
// Not here: an audited stretch, or one in which somebody records a key or an energy (whoever plays runs it on
// one thread, with the same bits); how many threads each group should have.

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

/// The job over a ClusterBlocks whose body solves in chunks (the overview). Life cycle: init at plan time,
/// after the blocks' own init; bind to an executor off the audio thread; then run() for each stretch on the
/// audio thread, inside the executor's block. It must outlive its binding, and the blocks it.
template <class T, class Body, int B>
class ClusterChunksJob {
  static_assert(SolvesInChunks<Body>);

 public:
  using Blocks = ClusterBlocks<T, Body, B>;
  static constexpr int kMostUnits = 256;     ///< units of a phase, at most
  static constexpr int kUnitPartials = 500;  ///< partials that a unit of the visits has, some: 0.6 to 1.5 us

  // =========================================================================================================
  // Plan time
  // =========================================================================================================

  /// Arena bytes for a job shared by at most `participants` threads. (How many strings there are does not
  /// matter: the first argument is there because the other job asks for it.)
  static std::size_t required_bytes(int /*strings*/, int participants) noexcept {
    constexpr std::size_t kUnits = kMostUnits;
    rt::JobPlan::Shape s;
    s.clusters = s.subblocks = 1;
    s.tables = s.phases = kPhases;
    s.units = kPhases * kUnits;
    s.max_table_units = kUnits;
    s.max_participants = participants;
    const std::size_t starts = static_cast<std::size_t>(participants) + 1;
    return rt::JobPlan::required_bytes(s) + Arena::bytes_for<rt::UnitSpec>(kUnits) +
           Arena::bytes_for<int>(kUnits + 1) + Arena::bytes_for<double>(kUnits) +
           Arena::bytes_for<double>(starts) + 2 * Arena::bytes_for<std::uint32_t>(kUnits) +
           Arena::bytes_for<std::uint32_t>(starts);
  }

  /// The plan for `blocks`, which is ready(). not_ready if it is not; invalid_argument for a body with more
  /// chunks and pieces than kMostUnits; out_of_memory for an arena too small.
  Status init(Arena& arena, Blocks& blocks, int participants) noexcept {
    plan_.reset();
    if (!blocks.ready()) return Status::not_ready;
    blocks_ = &blocks;
    chunks_ = blocks.body_->chunks(), sums_ = blocks.body_->later_pieces();
    if (chunks_ + sums_ > kMostUnits) return Status::invalid_argument;
    // The units' rows are only their numbers: what a unit writes is its pieces' or its chunk's.
    const std::span<rt::UnitSpec> units = arena.alloc<rt::UnitSpec>(kMostUnits);
    first_ = arena.alloc<int>(kMostUnits + 1);
    if (arena.failed()) return Status::out_of_memory;
    for (std::size_t u = 0; u < units.size(); ++u)
      units[u] = {static_cast<std::uint32_t>(u), static_cast<std::uint32_t>(u + 1)};
    cut_visits();
    const int size[kPhases] = {visits_, chunks_ + sums_, 1 + sums_};
    constexpr rt::UnitFn kWork[kPhases] = {&ClusterChunksJob::visit, &ClusterChunksJob::work_on_ends,
                                           &ClusterChunksJob::work_on_solution};
    rt::TableSpec tables[kPhases];
    rt::PhaseSpec phases[kPhases];
    for (std::uint32_t k = 0; k < kPhases; ++k) {
      tables[k] = {rt::ClaimScope::phase, units.first(static_cast<std::size_t>(size[k]))};
      phases[k] = {k, kWork[k], this, rt::PhaseRole::claims};
    }
    rt::ClusterSpec cluster;
    cluster.step = &ClusterChunksJob::step;
    cluster.ctx = this;
    cluster.rows = static_cast<std::uint32_t>(units.size());
    cluster.max_phases_per_sample = 4;  // at a block's start: visits, beginnings, solution, ends
    cluster.tables = tables;
    cluster.phases = phases;
    rt::SubBlockSpec outputs;
    outputs.kind = rt::SubBlockKind::trailing;
    outputs.cluster = 0;
    outputs.trail = &ClusterChunksJob::trail;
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
  /// from `sample_time` on; a block may be under way at either end. For each sample s, on the driver:
  /// hooks.catch_hammers(s), which may ask and hold the hammers as they are after it, and then hooks.copy(s),
  /// which copies what the outputs need of it. hooks.trail(s) makes the outputs behind that, sample after
  /// sample, on whichever thread takes that on. Only while the blocks are inside(). Refused as
  /// rt::JobPlan::run refuses: nothing has run.
  template <class Hooks>
  Status run(int samples, int participants, std::uint64_t sample_time,
             Hooks& hooks) noexcept BDSM_NONBLOCKING {
    hooks_ = &hooks;
    catch_ = [](void* h, int s) noexcept BDSM_NONBLOCKING { static_cast<Hooks*>(h)->catch_hammers(s); };
    copy_ = [](void* h, int s) noexcept BDSM_NONBLOCKING { static_cast<Hooks*>(h)->copy(s); };
    trail_ = [](void* h, int s) noexcept BDSM_NONBLOCKING { static_cast<Hooks*>(h)->trail(s); };
    samples_ = samples;
    part_ = blocks_->m_ % B == 0 ? Part::change : Part::begin;
    return plan_.run(samples, participants, sample_time);
  }

 private:
  static constexpr std::uint32_t kVisits = 0, kEnds = 1, kSolution = 2;  ///< the phases ...
  static constexpr std::uint32_t kPhases = 3;                            ///< ... and how many

  /// Where the driver goes on.
  enum class Part : std::uint8_t {
    change,  ///< at a block's edge: strings change places, then the visits
    begin,   ///< the beginnings of a sample whose predecessor has had its ends: a block's first, a job's
    solve,   ///< a sample's solution
    end,     ///< its ends, and the next one's beginnings where it follows
    leave,   ///< the sample is done
  };

  /// i as an index of an array.
  static constexpr std::size_t at(int i) noexcept { return static_cast<std::size_t>(i); }

  // =========================================================================================================
  // The units
  // =========================================================================================================

  /// Some neighbouring pieces of strings: the last block into them, the next one's heads
  /// (ClusterBlocks::visit).
  static void visit(void* ctx, std::uint32_t u, int /*participant*/) noexcept BDSM_NONBLOCKING {
    const auto& job = *static_cast<ClusterChunksJob*>(ctx);
    for (int p = job.first_[u]; p < job.first_[u + 1]; ++p) job.blocks_->visit(p);
  }
  /// A chunk's end of the sample that has been solved, and its beginning of the next one; or, from chunks_
  /// on, a piece of what the solution does in the next sample.
  static void work_on_ends(void* ctx, std::uint32_t u, int /*participant*/) noexcept BDSM_NONBLOCKING {
    const auto& job = *static_cast<ClusterChunksJob*>(ctx);
    Blocks& b = *job.blocks_;
    const int c = static_cast<int>(u);
    if (c >= job.chunks_) {
      if (job.ends_) b.body_->soon(c - job.chunks_);
      return;
    }
    if (job.ends_) b.ends_after(c, job.last_);
    if (job.closes_) b.each_struck(c, [&b](auto& key) noexcept BDSM_NONBLOCKING { b.close_key(key); });
    if (job.begins_) b.template ends_before<false>(c, b.m_);
  }
  /// The solution (unit 0, which the driver tries first), or a piece of what the last one's forces do two and
  /// more samples after theirs.
  static void work_on_solution(void* ctx, std::uint32_t u, int /*participant*/) noexcept BDSM_NONBLOCKING {
    Body& body = *static_cast<ClusterChunksJob*>(ctx)->blocks_->body_;
    if (u == 0)
      body.solve();
    else
      body.later(static_cast<int>(u) - 1);
  }
  /// The outputs of a sample that is done.
  static void trail(void* ctx, int sample, int /*participant*/) noexcept BDSM_NONBLOCKING {
    auto& job = *static_cast<ClusterChunksJob*>(ctx);
    job.trail_(job.hooks_, sample);
  }

  // =========================================================================================================
  // The driver
  // =========================================================================================================

  /// From one phase to the next (the overview's order). Returns the phase to be opened, or the sample's end.
  static int step(void* ctx, int sample, int /*stage*/, int /*participant*/) noexcept BDSM_NONBLOCKING {
    auto& job = *static_cast<ClusterChunksJob*>(ctx);
    Blocks& b = *job.blocks_;
    Body& body = *b.body_;
    const bool of_body =
        b.m_ % Body::kSamples == 0;  // the coming sample is the first of a block of the body's
    switch (job.part_) {
      case Part::change:
        b.change_places();
        job.part_ = Part::begin;
        return kVisits;
      case Part::begin:
        if (of_body && !b.begun_) body.turn();  // enter() has begun the very first one
        b.begun_ = b.begun_ && !of_body;
        job.ends_ = job.closes_ = false, job.begins_ = true;
        job.part_ = Part::solve;
        return kEnds;
      case Part::solve:
        if (of_body) body.open_ahead();
        b.answers_cut_ = b.answers_cut_ && b.m_ > 0;  // the block's first sample has seen to it
        body.offer();
        job.part_ = Part::end;
        return kSolution;
      case Part::end: {
        job.catch_(job.hooks_, sample);
        const bool more = sample + 1 < job.samples_;
        job.last_ = b.m_++;
        const bool edge = b.m_ % Body::kSamples == 0;  // of a block of the body's
        job.ends_ = true, job.closes_ = more && b.m_ == B;
        // Without look-ahead the pass for the body's next block takes in the forces of these very ends.
        job.begins_ = more && b.m_ < B && !(edge && body.ahead() == 0);
        if (job.begins_ && edge) body.turn();
        job.part_ = Part::leave;
        return kEnds;
      }
      case Part::leave:
        body.heard();
        job.copy_(job.hooks_, sample);
        job.part_ = job.begins_ ? Part::solve : b.m_ == B ? Part::change : Part::begin;
        return rt::kSampleEnd;
    }
    return rt::kSampleEnd;
  }

  // =========================================================================================================
  // Which unit is how long, and whose
  // =========================================================================================================

  /// What a visit to piece p costs, in partials: a string costs some 20 of them besides its own.
  [[nodiscard]] double cost_of_piece(int p) const noexcept {
    double c = 0.0;
    for (const auto& m : blocks_->in_piece(p)) c += m.own->bank().modes() + 20.0;
    return c;
  }
  /// The visits' units: neighbouring pieces until they have kUnitPartials partials together, or as many more
  /// as leave no more than kMostUnits units. first_ has each unit's first piece, and the end.
  void cut_visits() noexcept {
    const int pieces = blocks_->pieces_;
    double all = 0.0, in = 0.0;
    for (int p = 0; p < pieces; ++p) all += cost_of_piece(p);
    const double full = std::max(static_cast<double>(kUnitPartials), 2.0 * all / kMostUnits);
    visits_ = 0;
    first_[0] = 0;
    for (int p = 0; p < pieces; ++p) {
      in += cost_of_piece(p);
      if (in < full && p + 1 < pieces) continue;
      first_[at(++visits_)] = p + 1;
      in = 0.0;
    }
  }
  /// For each phase and each number of threads which of them tries which unit first.
  Status prefer(Arena& arena, int participants) noexcept {
    Deal d;
    d.cost = arena.alloc<double>(kMostUnits);
    d.owner = arena.alloc<std::uint32_t>(kMostUnits);
    d.order = arena.alloc<std::uint32_t>(kMostUnits);
    d.load = arena.alloc<double>(at(participants) + 1);
    d.starts = arena.alloc<std::uint32_t>(at(participants) + 1);
    if (arena.failed()) return Status::out_of_memory;
    for (int u = 0; u < visits_; ++u) {
      d.cost[at(u)] = 0.0;
      for (int p = first_[at(u)]; p < first_[at(u + 1)]; ++p) d.cost[at(u)] += cost_of_piece(p);
    }
    if (const Status s = deal(d, kVisits, visits_, participants, false); s != Status::ok) return s;
    // The other phases' units in nanoseconds, as measured for the board of record (the overview). For another
    // one the proportions are about the same, and only who begins with what depends on them.
    constexpr double kChunkNs = 640.0, kSolutionNs = 3500.0, kSoonNs = 1200.0, kLaterNs = 7200.0;
    double all = 0.0;
    for (int p = 0; p < sums_; ++p) all += blocks_->body_->cost_of_later(p);
    const auto sums = [&](int from, double ns) noexcept {
      for (int p = 0; p < sums_; ++p) d.cost[at(from + p)] = ns * blocks_->body_->cost_of_later(p) / all;
    };
    for (int c = 0; c < chunks_; ++c) d.cost[at(c)] = kChunkNs;
    sums(chunks_, kSoonNs);
    if (const Status s = deal(d, kEnds, chunks_ + sums_, participants, false); s != Status::ok) return s;
    d.cost[0] = kSolutionNs;
    sums(1, kLaterNs);
    return deal(d, kSolution, 1 + sums_, participants, true);
  }
  /// deal()'s room and what it is about.
  struct Deal {
    std::span<double> cost;           ///< per unit
    std::span<double> load;           ///< per thread what it has so far
    std::span<std::uint32_t> owner;   ///< per unit
    std::span<std::uint32_t> order;   ///< the units, each thread's after the one's before
    std::span<std::uint32_t> starts;  ///< per thread where its own begin there
  };
  /// The n units of a phase for 1 to `most` threads: the longest dealt out one after the other, each to the
  /// thread with the least so far; and to each thread its own in their order in memory. driver: unit 0 is
  /// the driver's whatever it costs.
  Status deal(const Deal& d, std::uint32_t phase, int n, int most, bool driver) noexcept {
    for (int threads = 1; threads <= most; ++threads) {
      const auto nobody = static_cast<std::uint32_t>(threads);
      std::fill_n(d.load.begin(), threads, 0.0);
      std::fill_n(d.owner.begin(), n, nobody);
      for (int left = n; left > 0; --left) {
        int longest = -1;
        for (int u = 0; u < n; ++u)
          if (d.owner[at(u)] == nobody && (longest < 0 || d.cost[at(u)] > d.cost[at(longest)])) longest = u;
        if (driver && left == n) longest = 0;
        const auto least = std::min_element(d.load.begin(), d.load.begin() + threads) - d.load.begin();
        d.owner[at(longest)] = static_cast<std::uint32_t>(least);
        d.load[static_cast<std::size_t>(least)] += d.cost[at(longest)];
      }
      std::size_t next = 0;
      for (std::uint32_t t = 0; t < nobody; ++t) {
        d.starts[t] = static_cast<std::uint32_t>(next);
        for (int u = 0; u < n; ++u)
          if (d.owner[at(u)] == t) d.order[next++] = static_cast<std::uint32_t>(u);
      }
      d.starts[nobody] = static_cast<std::uint32_t>(next);
      if (const Status s =
              plan_.set_preference(0, phase, threads, d.order.first(at(n)), d.starts.first(at(threads) + 1));
          s != Status::ok)
        return s;
    }
    return Status::ok;
  }

  using HookFn = void (*)(void* hooks, int sample) noexcept BDSM_NONBLOCKING;
  Blocks* blocks_ = nullptr;  ///< what it carries on
  rt::JobPlan plan_;
  std::span<int> first_;  ///< per unit of the visits its first piece, and the end of the last
  int visits_ = 0;        ///< how many of these units
  int chunks_ = 0;        ///< the body's chunks
  int sums_ = 0;          ///< the pieces of its later sums
  // Of the job under way: written by the caller before it, or by the driver between two phases.
  void* hooks_ = nullptr;  ///< run()'s, and its three functions
  HookFn catch_ = nullptr;
  HookFn copy_ = nullptr;
  HookFn trail_ = nullptr;
  int samples_ = 0;           ///< the job's length
  int last_ = 0;              ///< the sample whose ends are due, by its place in the block
  bool ends_ = false;         ///< the present phase of ends has the ends of sample last_ ...
  bool closes_ = false;       ///< ... and the struck keys' end of a block
  bool begins_ = false;       ///< ... and the beginnings of the sample after it
  Part part_ = Part::change;  ///< where the driver goes on
};

}  // namespace bdsm
