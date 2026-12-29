#pragma once
// -- Tests / The turns: a job's participants one at a time, in an order that somebody chose ----------------
// OBJECT:    TurnPool, an executor whose participants take turns: each is a thread, one of them runs at a
//            time, and at every switch point of the job code (rt/sync.hpp's Switch) an Order says who goes
//            on; two Orders, SeededOrder, which draws, and EveryOrder, which goes through them all; and
//            TurnWait, the wait policy that a job runs under there.
// INVARIANT: one participant runs at a time, from one of its switch points to its next; the turn goes only to
//            one that can go on, so the same choices give the same run; if nobody can go on, or a job goes
//            round without end, the pool says where everybody stands and ends the program. The job code is
//            the pools' own, unchanged.
// ENFORCED:  test: test_turns.cpp (the orders of jobs small enough to count another way; the same seed, the
//            same run; a job that nobody can finish; the executor's refusals); structural (the job code
//            waits nowhere but in the policy's wait_for).
// SEE:       ADR-0003 5.3 and 7.4 ("Deterministic interleaving"); rt/job.hpp (the job code); test_pool.hpp
//            (the pool whose threads run at once, and whose controls make them late or uneven);
//            t21/test_t21_turns.cpp (the cluster's jobs under it).
//
// Why take turns. When a job's participants run at once, which orders of their claims a test meets is up to
// the machine: most of the time the same few. A mistake that needs one worker to come late, just between two
// claims of another, may wait for months. Here the order is a choice, so a test can draw one from a seed and
// have it again, or go through every one that a small job has.
//
// Where the turn can go to another. The job code calls its wait policy at a few places, and these are all of
// them, with one more at either end of a job:
//
//   where the holder of the turn is       who may go on next
//   run() has published a job and the     itself, or anybody else who can: a worker may be deep in the job
//   caller has not entered it             before the caller's first step
//   before a claim (before_claim)         the same
//   with a unit claimed and nothing of    the same: so a claimed unit may be the last of its phase to run,
//   it run (unit_boundary, unit_begin)    which is what a missing wait does not survive
//   behind a store that somebody may      the same: so what the store announces is taken up at once, before
//   wait for (signal)                     whoever made it does anything else
//   at a wait (wait_for)                  itself if its condition holds, or anybody else who can
//   leaving its job                       anybody else who can
//
// Between two such places a participant runs undisturbed: a whole unit and its count, or the driver's serial
// work between two phases.
//
// Who can go on: a participant at a claim or with a unit in hand; one whose condition holds; a worker that
// has not taken the newest job yet, unless the order keeps it away from that job. So a worker may come at any
// time, or not at all. When run() has returned, the caller has the turn, and a worker may still stand inside
// the job: before a claim that it will lose, or at its wait for work. It goes on, and leaves, whenever a
// later job or quiesce() gives it a turn (ADR-0003 5.2's stragglers).
//
// What this finds, and what it cannot. It finds what goes wrong when units run in another order. Two kinds of
// mistake are beyond it, since here nothing happens between two of the job code's own loads and stores. A
// missing acquire or release is ThreadSanitizer's to find, on threads that run at once; under turns it finds
// none, because handing one over orders everything. Two atomic accesses in the wrong order are no data race:
// ThreadSanitizer cannot say anything about them, and only threads that run at once, and late enough at the
// right moment (test_pool.hpp's controls), can meet them. And before_claim always advises the claim: units
// passed over, in a perturbed claim order, are those controls' too.
//
// Threads, although one is enough at a time: so each participant has its own floating-point control, as in a
// pool, and the job code is what runs in the plug-in, with nothing rewritten (ADR-0003 14). A turn is handed
// over by a store and a wake. Whoever waits for one looks for a short while and then sleeps, so eight
// participants need one core. But they need it free: among programs that keep every core busy, a woken thread
// waits for its time slice, and a turn that costs two microseconds alone costs a quarter of a millisecond and
// more. A test of a million turns runs alone, therefore (RUN_SERIAL in tests/cpp/CMakeLists.txt).
//
// Not here: how long anything takes, for which these runs say nothing.

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>

#include "bdsm/config.hpp"
#include "bdsm/pools/escape.hpp"
#include "bdsm/rt/executor.hpp"
#include "bdsm/rt/sync.hpp"

namespace bdsmtest::turns {

/// The most participants a pool takes.
inline constexpr int kMost = 16;

// ===========================================================================================================
// Orders
// ===========================================================================================================

/// Who goes on: asked by the participant that has the turn, while every other one stands still. An order
/// belongs to one pool at a time.
class Order {
 public:
  Order() = default;
  Order(const Order&) = delete;
  Order& operator=(const Order&) = delete;
  virtual ~Order() = default;
  /// A job of `participants` has been published. The workers that stay away from it, a bit each (bit p): a
  /// pool's workers may be absent from any job (ADR-0003 5.4), and nobody may wait for them.
  virtual std::uint32_t job(int /*participants*/) noexcept { return 0; }
  /// One of n participants (n >= 2), as an index into `who`, their numbers. `stays`: the first of them is
  /// the one that has the turn, and could keep it. Allocates nothing.
  virtual int choose(const int* who, int n, bool stays) noexcept = 0;
};

/// Orders drawn from a seed. Each job draws a manner first, since an even draw at every point makes some
/// orders very rare, a worker that comes only at the end among them:
///   even     whoever can go on, all alike
///   long     the one that has the turn keeps it 7 times in 8
///   in turn  always the next one
///   late     one participant, drawn too, goes on only when nobody else can
/// And in one job of four, each worker stays away with a chance of one half.
class SeededOrder final : public Order {
 public:
  explicit SeededOrder(std::uint64_t seed) noexcept : state_(mixed(seed)) {}
  /// Draws the job's manner, who is late in it, and who stays away.
  std::uint32_t job(int participants) noexcept override {
    manner_ = static_cast<Manner>(draw(4));
    late_ = draw(participants);
    return draw(4) == 0 ? static_cast<std::uint32_t>(draw(1 << 16)) : 0;
  }
  int choose(const int* who, int n, bool stays) noexcept override {
    switch (manner_) {
      case Manner::even:
        break;
      case Manner::long_turns:
        if (stays && draw(8) != 0) return 0;
        break;
      case Manner::in_turn:
        return stays ? 1 : 0;
      case Manner::late:
        for (int i = 0; i < n; ++i)
          if (who[i] == late_) return (i + 1 + draw(n - 1)) % n;
        break;
    }
    return draw(n);
  }

 private:
  /// The class comment's four.
  enum class Manner : std::uint8_t { even, long_turns, in_turn, late };
  /// splitmix64's mixing of a word. The generator's state counts up by a constant, so the seed goes through
  /// it too: seeds one apart would else be one stream, a draw apart.
  static std::uint64_t mixed(std::uint64_t z) noexcept {
    z = (z ^ (z >> 30U)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27U)) * 0x94D049BB133111EBULL;
    return z ^ (z >> 31U);
  }
  /// A number in 0 .. n - 1 (splitmix64).
  int draw(int n) noexcept {
    state_ += 0x9E3779B97F4A7C15ULL;
    return static_cast<int>(mixed(state_) % static_cast<std::uint64_t>(n));
  }

  std::uint64_t state_;           ///< the generator's
  Manner manner_ = Manner::even;  ///< of the last job
  int late_ = 0;                  ///< who goes last in a job of the manner `late`
};

/// Every order, one a run: the runs are a tree whose forks are the choices, and it is gone through depth
/// first. A run must begin at the same state each time, so that it meets the same forks for the same
/// choices; next() moves on to the first order not seen yet.
///
///   EveryOrder order;
///   do { build the job anew; run it under a TurnPool with `order`; look at it } while (order.next());
///
/// Which workers stay away from a job is a choice as well, its first: each set of them has its orders.
///
/// `most_taken`: at most so many times in a run is the turn taken from a participant that could have kept
/// it. Most mistakes need one or two such moments, and without a bound there are too many orders even for
/// two participants. A turn that its holder has to give up costs nothing. One is enough for a worker that
/// comes at a bad moment. A missing wait needs two: one that brings the worker in, one that takes the turn
/// away from it while its unit is claimed and has not run.
class EveryOrder final : public Order {
 public:
  static constexpr int kUnbounded = 1 << 30;  ///< most_taken: as many as there are

  explicit EveryOrder(int most_taken = kUnbounded) : most_taken_(most_taken) { path_.reserve(kDeepest); }
  /// The fork of who stays away.
  std::uint32_t job(int participants) noexcept override {
    const int sets = 1 << (participants - 1);
    return sets == 1 ? 0 : static_cast<std::uint32_t>(choose(nullptr, sets, false)) << 1U;
  }
  /// The fork's choice in this run. Keeping the turn is the first of them.
  int choose(const int* /*who*/, int n, bool stays) noexcept override {
    if (stays && taken_ >= most_taken_) return 0;
    if (at_ == path_.size()) {
      if (at_ == kDeepest) {
        broken_ = true;
        return 0;
      }
      path_.push_back({n, 0});
    }
    const Fork& f = path_[at_++];
    if (f.of != n) broken_ = true;
    const int pick = std::min(f.pick, n - 1);
    if (stays && pick != 0) ++taken_;
    return pick;
  }
  /// The next order, or false: there is none left (or broken()).
  bool next() noexcept {
    ++orders_;
    if (at_ != path_.size()) broken_ = true;  // the run ended before the forks it was to follow
    while (!path_.empty() && path_.back().pick + 1 == path_.back().of) path_.pop_back();
    at_ = 0;
    taken_ = 0;
    if (path_.empty() || broken_) return false;
    ++path_.back().pick;
    return true;
  }
  /// The orders gone through so far.
  [[nodiscard]] std::uint64_t orders() const noexcept { return orders_; }
  /// A run did not meet the forks of the one before it: it did not begin at the same state, or something
  /// besides the order decides what the job does. What was gone through is then not every order.
  [[nodiscard]] bool broken() const noexcept { return broken_; }

 private:
  static constexpr std::size_t kDeepest = 1U << 16U;  ///< forks in a run; choose() allocates nothing up to it
  /// One choice of the run.
  struct Fork {
    int of;    ///< the participants that could go on (or the sets of workers that could stay away)
    int pick;  ///< the one that does, as an index into choose()'s `who` (or the set that does)
  };
  std::vector<Fork> path_;    ///< the forks of the run in their order, those before at_ met already
  std::size_t at_ = 0;        ///< the next fork
  int most_taken_;            ///< the bound
  int taken_ = 0;             ///< turns taken in this run from a participant that could have kept them
  std::uint64_t orders_ = 0;  ///< orders()
  bool broken_ = false;       ///< broken()
};

// ===========================================================================================================
// The pool
// ===========================================================================================================

/// What a participant stands at.
enum class Stands : std::uint8_t {
  outside,  ///< outside every job
  ready,    ///< inside one, and able to go on
  waiting,  ///< inside one, and able to go on once its condition holds
};

class TurnPool;

// Handing a turn over blocks, which an executor's audio-thread functions and the job functions may not: the
// pools' escape (escape.hpp), for a pool that is no real-time one.
BDSM_POOLS_ESCAPE_BEGIN

/// One participant. Whoever has the turn reads and writes every seat; `turns` hands it over.
struct alignas(bdsm::rt::kSharingGranule) Seat {
  std::atomic<std::uint32_t> turns{0};  ///< the turns it has been given; it waits for the next
  TurnPool* pool = nullptr;             ///< whose it is
  int number = 0;                       ///< the participant
  Stands stands = Stands::outside;      ///< where it is
  bool (*done)(const void*) = nullptr;  ///< waiting: whether it can go on, asked of `condition`
  const void* condition = nullptr;      ///< the job code's condition, on the participant's own stack
  bdsm::rt::SwitchPoint at{};           ///< its last switch point, for the report
  std::uint64_t job = 0;                ///< the last job it took (its generation)
  std::uint64_t jobs = 0;               ///< the jobs it has taken
  std::uint64_t units = 0;              ///< the units it has run, over all jobs
};

/// The executor (the overview). One thread calls run(), begin_block(), end_block(), quiesce() and the
/// destructor, and is participant 0. It has the turn whenever it is outside a job. The threads are made at
/// construction and sleep while they have no turn.
class TurnPool final : public bdsm::rt::Executor {
 public:
  /// A pool of `participants` (1 to kMost, or the program ends) whose turns `order` hands out; it outlives
  /// the pool.
  TurnPool(int participants, Order& order) : participants_(participants), order_(&order) {
    if (participants < 1 || participants > kMost) {
      std::fprintf(stderr, "turns: a pool of %d participants, and 1 to %d are possible\n", participants,
                   kMost);
      std::_Exit(3);
    }
    for (int p = 0; p < participants_; ++p) {
      seat(p).pool = this;
      seat(p).number = p;
    }
    threads_.reserve(static_cast<std::size_t>(participants_));
    for (int p = 1; p < participants_; ++p) threads_.emplace_back([this, p] { work(seat(p)); });
  }
  /// The same with an order of its own.
  TurnPool(int participants, std::unique_ptr<Order> order) : TurnPool(participants, *order) {
    own_ = std::move(order);
  }
  /// Everybody leaves their jobs, then the program.
  ~TurnPool() {
    quiesce();
    stop_ = true;
    for (int p = 1; p < participants_; ++p) give(seat(p));
    for (std::thread& t : threads_) t.join();
  }
  TurnPool(const TurnPool&) = delete;
  TurnPool& operator=(const TurnPool&) = delete;

  // Executor's members (rt/executor.hpp documents each).
  [[nodiscard]] int max_participants() const noexcept BDSM_NONBLOCKING override { return participants_; }
  [[nodiscard]] bdsm::Status begin_block(std::uint64_t /*block_id*/,
                                         int participants) noexcept BDSM_NONBLOCKING override {
    const bdsm::Status s = gate_.begin(participants, participants_);
    if (s == bdsm::Status::ok) in_block_ = participants;
    return s;
  }
  void end_block() noexcept BDSM_NONBLOCKING override {
    if (running_) return;
    gate_.end();
    in_block_ = 1;
  }
  [[nodiscard]] bdsm::Status run(const bdsm::rt::Job& job,
                                 int participants) noexcept BDSM_NONBLOCKING override {
    const bdsm::Status s = gate_.admit(job, participants, participants_);
    if (s != bdsm::Status::ok) return s;
    if (running_ || generation_ == bdsm::rt::kMaxGeneration) return bdsm::Status::not_ready;
    job_ = job;
    cap_ = participants;
    ++generation_;
    points_ = 0;
    absent_ = order_->job(participants);
    running_ = true;
    offer(seat(0), {});  // the workers may have begun before the caller does
    enter(seat(0));
    running_ = false;
    stragglers_ += static_cast<std::uint64_t>(inside());
    return bdsm::Status::ok;
  }
  /// Whoever is still inside a job goes on until they have left it.
  void quiesce() noexcept override {
    const auto nobody_inside = [this] { return inside() == 0; };
    points_ = 0;
    wait(seat(0), {}, nobody_inside);
    seat(0).stands = Stands::outside;
  }

  // What the runs were, for the caller between jobs.
  /// The jobs run so far (the last one's generation).
  [[nodiscard]] std::uint64_t generation() const noexcept { return generation_; }
  /// The jobs that participant p has taken, and the units it has run in them.
  [[nodiscard]] std::uint64_t jobs(int p) const noexcept { return seats_[static_cast<std::size_t>(p)].jobs; }
  [[nodiscard]] std::uint64_t units(int p) const noexcept {
    return seats_[static_cast<std::size_t>(p)].units;
  }
  /// The workers that the order kept away from the last job, a bit each.
  [[nodiscard]] std::uint32_t absent() const noexcept { return absent_; }
  /// Workers that still stood inside their job when run() returned, over all jobs (5.2's stragglers), and the
  /// units that were run in a job whose run() had returned: none, if the claims and the waits are right.
  [[nodiscard]] std::uint64_t stragglers() const noexcept { return stragglers_; }
  [[nodiscard]] std::uint64_t straggler_units() const noexcept { return straggler_units_; }
  /// Workers inside a job now.
  [[nodiscard]] int inside() const noexcept {
    int n = 0;
    for (int p = 1; p < participants_; ++p)
      n += seats_[static_cast<std::size_t>(p)].stands != Stands::outside ? 1 : 0;
    return n;
  }
  /// Every turn so far as one number: whose it became, and where that participant stood. Two runs of equal
  /// traces went the same way.
  [[nodiscard]] std::uint64_t trace() const noexcept { return trace_; }
  /// Where everybody stands (a watchdog's report, and the pool's own before it ends the program).
  void dump(std::FILE* f) const {
    static constexpr const char* kStands[] = {"outside", "ready", "waiting"};
    std::fprintf(f, "turns: %d participants, job %llu (cap %d), %llu switch points in it\n", participants_,
                 static_cast<unsigned long long>(generation_), cap_,
                 static_cast<unsigned long long>(points_));
    for (int p = 0; p < participants_; ++p) {
      const Seat& s = seats_[static_cast<std::size_t>(p)];
      std::fprintf(f, "  %d: %s, job %llu, switch %d, cluster %d, unit %d, sample %d, ticket %llx\n", p,
                   kStands[static_cast<int>(s.stands)], static_cast<unsigned long long>(s.job),
                   static_cast<int>(s.at.what), s.at.cluster, s.at.unit, s.at.sample,
                   static_cast<unsigned long long>(s.at.ticket));
    }
  }

  // -- For the policy (TurnWait), on the participant that has the turn --------------------------------------

  /// `me` could go on at once: the turn may go to another first.
  void offer(Seat& me, const bdsm::rt::SwitchPoint& at) noexcept {
    me.stands = Stands::ready;
    me.at = at;
    pass(me, true);
  }
  /// `me` has claimed a unit and is about to run it: a straggler's, if run() has returned by then.
  void unit(Seat& me, const bdsm::rt::SwitchPoint& at) noexcept {
    ++me.units;
    offer(me, at);
    if (!running_ || me.job != generation_) ++straggler_units_;
  }
  /// `me` can go on only once done() holds: the turn goes round until it does.
  template <class Done>
  void wait(Seat& me, const bdsm::rt::SwitchPoint& at, Done&& done) noexcept {
    me.at = at;
    me.condition = &done;
    me.done = [](const void* c) {
      return static_cast<bool>((*static_cast<std::remove_reference_t<Done>*>(const_cast<void*>(c)))());
    };
    do {
      me.stands = Stands::waiting;
      pass(me, done());
    } while (!done());
    me.stands = Stands::ready;
  }

 private:
  Seat& seat(int p) noexcept { return seats_[static_cast<std::size_t>(p)]; }

  /// Whether s can go on (the overview).
  [[nodiscard]] bool can_go(const Seat& s) const noexcept {
    switch (s.stands) {
      case Stands::ready:
        return true;
      case Stands::waiting:
        return s.done(s.condition);
      case Stands::outside:  // a worker: is there a job for it that it has not taken?
        return running_ && s.job < generation_ && s.number > 0 && s.number < std::min(cap_, in_block_) &&
               (absent_ >> static_cast<unsigned>(s.number) & 1U) == 0;
    }
    return false;
  }
  /// The turn goes to whom the order says, `me` too if it `can_stay`. Returns when `me` has it again.
  void pass(Seat& me, bool can_stay) noexcept {
    const std::uint32_t before = me.turns.load(std::memory_order_relaxed);
    if (hand_over(me, can_stay)) take(me, before);
  }
  /// Chooses who goes on, among `me` if it `can_stay` and whoever else can, and gives them the turn; false:
  /// it stays with `me`.
  bool hand_over(const Seat& me, bool can_stay) noexcept {
    int who[kMost];
    int n = 0;
    if (can_stay) who[n++] = me.number;
    for (int i = 1; i < participants_; ++i) {
      const int p = (me.number + i) % participants_;
      if (can_go(seat(p))) who[n++] = p;
    }
    if (n == 0) stop("nobody can go on");
    if (++points_ > kMostPoints) stop("a job goes round without end");
    Seat& next = seat(who[n == 1 ? 0 : order_->choose(who, n, can_stay)]);
    trace_ = (trace_ ^ static_cast<std::uint64_t>(next.number + 1) ^ (next.at.ticket << 8U) ^
              (static_cast<std::uint64_t>(next.at.what) << 4U)) *
             0x100000001B3ULL;
    if (&next == &me) return false;
    give(next);
    return true;
  }
  /// The turn is s's: everything this thread wrote is there for it (release, acquire).
  static void give(Seat& s) noexcept {
    [[maybe_unused]] const bdsm::pools::RealtimeOff off{};
    s.turns.fetch_add(1, std::memory_order_release);
    s.turns.notify_one();
  }
  /// Waits for a turn after the `before`th: a short look, then asleep.
  static void take(Seat& me, std::uint32_t before) noexcept {
    [[maybe_unused]] const bdsm::pools::RealtimeOff off{};
    for (int i = 0; i < kLooks; ++i) {
      if (me.turns.load(std::memory_order_acquire) != before) return;
      bdsm::rt::cpu_relax();
    }
    while (me.turns.load(std::memory_order_acquire) == before)
      me.turns.wait(before, std::memory_order_acquire);
  }

  /// One participant's part of the last published job.
  void enter(Seat& me) noexcept {
    me.job = generation_;
    ++me.jobs;
    me.stands = Stands::ready;
    // Every other participant is on a second group of cores.
    job_.fn(bdsm::rt::JobCall{job_.ctx, &me, generation_, job_.fp_control, me.number, cap_, job_.kind,
                              me.number % 2});
    me.stands = Stands::outside;
  }
  /// A worker's thread: a job for each first turn it gets outside one; it leaves the job by handing the turn
  /// on, to itself if a newer job is there for it.
  void work(Seat& me) noexcept {
    std::uint32_t before = 0;
    for (;;) {
      take(me, before);
      if (stop_) return;
      do {
        enter(me);
        before = me.turns.load(std::memory_order_relaxed);
      } while (!hand_over(me, can_go(me)));
    }
  }
  /// A job that would never end: says why and where everybody stands, and ends the program, with the status
  /// that the watchdog (watchdog.hpp) ends a hang with. There is no way back from here: the job code has
  /// none.
  [[noreturn]] void stop(const char* why) const noexcept {
    [[maybe_unused]] const bdsm::pools::RealtimeOff off{};
    std::fprintf(stderr, "turns: %s\n", why);
    dump(stderr);
    std::fflush(nullptr);  // the test's own report so far too
    std::_Exit(3);
  }

  static constexpr int kLooks = 200;                         ///< looks before it sleeps: microseconds
  static constexpr std::uint64_t kMostPoints = 200'000'000;  ///< switch points in a job, half a minute's
  const int participants_;                                   ///< the most a job may have
  Order* const order_;                                       ///< who goes on
  std::unique_ptr<Order> own_;                               ///< order_, if it is the pool's own
  std::array<Seat, kMost> seats_{};                          ///< the participants, 0 the caller
  std::vector<std::thread> threads_;                         ///< the workers
  bdsm::rt::BlockGate gate_;                                 ///< the executor contract's refusals
  // The last published job, and what the workers may do with it: written and read by whoever has the turn.
  bdsm::rt::Job job_{};                          ///< it
  int cap_ = 1;                                  ///< its participants at most
  int in_block_ = 1;                             ///< the open block's
  std::uint32_t absent_ = 0;                     ///< the workers that stay away from it, a bit each
  std::uint64_t generation_ = 0;                 ///< its number; generation()
  bool running_ = false;                         ///< the caller is inside run()
  bool stop_ = false;                            ///< the workers leave their loops
  std::uint64_t points_ = 0;                     ///< switch points of the job so far
  std::uint64_t stragglers_ = 0;                 ///< stragglers()
  std::uint64_t straggler_units_ = 0;            ///< straggler_units()
  std::uint64_t trace_ = 0xCBF29CE484222325ULL;  ///< trace() (FNV-1a over the turns)
};

BDSM_POOLS_ESCAPE_END

// ===========================================================================================================
// The wait policy
// ===========================================================================================================

/// The job code's policy under a TurnPool (rt/sync.hpp's WaitPolicy), one a participant and job, built on its
/// seat: every call from the job code goes to the pool. The caller of a job that works ahead
/// (rt/list_job.hpp) has no seat before its first run(). There is nobody else in the job then, and it goes
/// on.
class TurnWait {
 public:
  static constexpr bool kSerial = false;    ///< any number of participants
  static constexpr bool kRealtime = false;  ///< a waiting participant sleeps
  /// `wait_ctx` is the participant's Seat (TurnPool::enter).
  explicit TurnWait(void* wait_ctx) noexcept : me_(static_cast<Seat*>(wait_ctx)) {}
  // The pool's escape again, for these bodies alone.
  BDSM_POOLS_ESCAPE_BEGIN
  /// The turn may go to another before the claim, which is then made.
  [[nodiscard]] bdsm::rt::ClaimAdvice before_claim(const bdsm::rt::SwitchPoint& at) noexcept
      BDSM_NONBLOCKING {
    if (me_ != nullptr) me_->pool->offer(*me_, at);
    return bdsm::rt::ClaimAdvice::claim;
  }
  /// The turn may go to another before a claimed unit runs; not after it, since the next switch point is the
  /// next claim or wait.
  void unit_boundary(const bdsm::rt::SwitchPoint& at) noexcept BDSM_NONBLOCKING {
    if (me_ != nullptr && at.what == bdsm::rt::Switch::unit_begin) me_->pool->unit(*me_, at);
  }
  /// The turn goes round until done() holds.
  template <class Done>
  void wait_for(const bdsm::rt::SwitchPoint& at, Done&& done,
                bdsm::rt::Progress& /*progress*/) noexcept BDSM_NONBLOCKING {
    if (me_ != nullptr) me_->pool->wait(*me_, at, done);
  }
  /// The turn may go to another behind a store that somebody may wait for. (Nobody needs a wake: who waits is
  /// asked again at every switch point.)
  void signal(bdsm::rt::Progress& /*progress*/) noexcept BDSM_NONBLOCKING {
    if (me_ != nullptr) me_->pool->offer(*me_, me_->at);
  }
  BDSM_POOLS_ESCAPE_END
  /// Nothing: no loop of the job code waits by itself.
  void relax() noexcept {}

 private:
  Seat* me_;  ///< the participant, or null
};
static_assert(bdsm::rt::WaitPolicy<TurnWait>);

}  // namespace bdsmtest::turns
