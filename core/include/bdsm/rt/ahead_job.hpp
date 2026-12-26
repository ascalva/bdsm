#pragma once
// -- Runtime / AheadJob: work that is due later, done by a group of threads of its own ----------------------
// OBJECT:    a job whose result the caller needs not now but at a known later point, such as how the
//            soundboard would move in the next block of samples. The caller opens a round of it when the
//            inputs are there, goes on with something else, and closes the round when it needs the result;
//            in between the workers of an executor of their own (a second pool) do the round's pieces.
// INVARIANT: every piece of a round runs exactly once: a group's preparation before its units, its finish
//            after them, the join after every group, and all of it after the round before; if the groups are
//            to follow each other, none of a group's pieces before the finish of the group ahead of it.
//            close() returns only when its round is done, whoever comes: what no worker has taken the caller
//            does itself.
//            Which thread runs a piece, and when, changes no result, because the pieces share nothing but
//            what this order hands on, and run under the floating-point control that the caller had when it
//            opened the round. A worker that comes late for a round takes nothing of it, and none stays
//            longer than two rounds. The functions of a round neither allocate nor lock nor call the system
//            (BDSM_NONBLOCKING).
// ENFORCED:  structural (a unit is taken by moving its share's cursor, whose word names the round); test:
//            test_ahead_job.cpp (the serial twin's bits and every piece once, for 1 to 8 participants under
//            seeded delays, stops, absences and stragglers, with spinning and with parking waits, also under
//            ThreadSanitizer; groups that follow each other; two jobs for one group of threads; the refusals;
//            the round's floating-point control on every thread; how long a worker stays); static:
//            BDSM_NONBLOCKING, by -Werror=function-effects in the tests wherever the compiler has it.
// SEE:       ADR-0012 6.1 and 6.2 (the pass ahead, and the second group of threads); ADR-0003 5.2 to 5.4
//            (the protocol of the engine's other jobs, whose words and rules this one uses); job.hpp (those
//            jobs, which the caller takes part in until they are done); sync.hpp (the words, the wait
//            policies); executor.hpp (who calls the job function); assemblies/live_pass.hpp (the user).
//
// Two kinds of parallel work. In a JobPlan (job.hpp) the caller and its workers share the work of the
// samples that are due now, and the caller leaves the job when it is done. Here the work is due later, and
// the caller has none of it to do if the workers keep up:
//
//   the caller       | open  the strings' four samples                     close | open  the next four ...
//   the workers      |  units ... units, finish, join (done)    spinning         |  units ...
//
// So the workers can sit on other cores than the strings' own, and the two groups of threads meet once a
// round and not several times a sample.
//
// Two rounds may be open at the same time. The second begins when the first is done, and the workers go over
// to it by themselves. So they have work although the caller is busy for longer than a round lasts, and the
// caller need not wait for a round that has taken a little longer than its own work:
//
//   the caller       | long work ............. | short | short | short | long work ...
//   the workers      | round 1 | round 2 | . . | round 3 | round 4 | round 5 | ...
//
// A round. Its work is given as pieces (AheadSpec): groups, each with units (for the board: bands of
// frequency, and up to 64 modes of a band).
//
//   prepare(g)   once for each group, before its units      by whoever comes to the group first
//   unit(p)      in any order, side by side                 by whoever takes it
//   finish(g)    once, after the group's last unit          by the thread that ended this unit
//   join()       once, after the last group's finish        by the thread that ended this one
//
// Who takes what. The units, in their order, are cut into as many shares of about the same cost as there
// are workers. Each worker begins with its own share, so that it meets nobody and finds its numbers in its
// cache from round to round; then it takes what the others have left. A share has a cursor, the next unit
// that nobody has taken, and to take a unit is to move the cursor by one (a compare-and-swap).
//
// Groups that follow each other (AheadSpec::in_order). Some work comes in steps, each of which needs all of
// the one before it: a long Fourier transform, for one, is a step along the rows of a table and then a step
// along its columns. Each step is a group then, and the round keeps their order:
//
//   the workers      | units of step 0, side by side | units of step 1 | units of step 2, side by side | join
//
// The units have one share, so that its cursor meets the steps in their order. When it stands at the first
// unit of step g, that unit can be taken as soon as the finish of step g - 1 is over, and whoever wants it
// waits: at most for the units that others have begun. So the end of a step costs every thread up to one
// unit's length. Few steps are better than many, and short units better than long ones.
//
// The words, each alone on its granule (sync.hpp says why). All of them only grow. r is the round's number,
// 1, 2, ...; "two" words are used in turns, by odd and by even rounds, because two rounds may be open:
//
//   word          one per   holds                           written by          read by
//   closed        job       the last round that is done     who runs join()     the caller; workers, first
//   open      two a job     r, and how many shares it has   the caller          the workers, second
//   cursor    two a share   r, and the next unit            caller; takers      whoever wants a unit
//   preparing     group     the last round claimed          the preparer        the group's units
//   prepared      group     the last round prepared         the preparer        the group's units
//   units done    group     how many, all rounds together   whoever ends one    the same
//   groups done   job       how many, all rounds together   whoever ends one    the same; in order: takers
//
// Counts are never reset: the unit that brings a group's count to r times its units was the round's last.
// They wrap at 2^32, and so does the number they are compared with.
//
// Why it is safe:
// - What the caller wrote before open() reaches the workers by the open word (release, acquire), a group's
//   preparation its units by `prepared`, the units' results the finish by the count (each step of it both
//   acquires and releases), the groups' the join and, in order, the next group likewise, and all of it the
//   caller by `closed`.
// - A worker reads nothing but the words, and the plan, which never changes, until it has taken a unit
//   (job.hpp's rule R1). A round is not done, and close() doesn't return, while a taken unit runs. So
//   whoever has a unit finds everything standing still, if the caller keeps its side: while round r is open
//   it writes nothing that r reads or writes. What it puts down for round r + 1 needs a place of its own.
// - A worker takes units of round r only after `closed` has said that round r - 1 is done. So the counts are
//   those of one round at a time, and what one round leaves the next one finds.
// - A straggler, a worker still busy with the idea of round r when that is long over, finds in every cursor
//   either a later round or the end of its share. It takes nothing of r. Then it goes on to round r + 1, or
//   leaves if that one's place has gone to a later round too; its pool calls it again for what is open now.
// - Nobody waits but for work that a running thread has begun: a unit for its group's preparation; whoever
//   wants the first unit of a group that is not open yet, a worker between two rounds and the caller in
//   close() for the pieces that others have taken. A thread that the system stops in the middle of a piece
//   holds up the round until it runs again; that no protocol can mend (ADR-0003 5.2).
//
// The two sides' blocks. A pool's workers sleep between the host's buffers and take jobs only while one is
// open (Executor::begin_block). A round may stay open over a buffer's end; ask() then offers it to the
// workers again once the next buffer has begun.
//
// Two jobs for one group. The board's threads may have a second kind of work that is due later still, such as
// the sound at the microphones, which comes every 64 samples beside a pass for every 4. A job for that stands
// behind the first one (bind_behind). Whoever is asked for either of them looks at both:
//
//   a worker   | round 1 of the first | a unit behind | a unit behind | round 2 | a unit behind | ...
//
// It takes what the first one has. When nothing is left of that, or nothing yet, it takes one unit of the job
// behind and looks at the first again. So a round of the first waits for one such unit at the most, and those
// should be short: some 5 us. A unit whose group another thread is preparing is left alone, because whoever
// took it would have to wait. At the end of a step of the job behind (groups in order) the worker watches for
// both: the next step, and the next round of the first. If it left instead, it would be back only with that
// round, and the step after would be done by the few that had stayed. The caller opens and closes the rounds
// of each job by themselves.
//
// How long a worker stays. For two rounds at most, then it goes back to its pool. If it stayed for as long as
// there is a round, it would never come back when the rounds outlast the pauses between the buffers, and the
// pool counts on it: to begin the next buffer with the workers that are there, and to let each of them sleep
// now and then, because macOS takes the real-time class from a thread that computes for a second without a
// rest (ADR-0003 3.7). Nothing is lost by leaving: a round that is opened later is a new job for the pool.
// Even so a worker may still be at the last buffer's rounds when the next one has come and gone, so who came
// to a buffer (BlockStats) is not who worked in it.
//
// A fork. A child process has the memory of its parent and none of its threads. A round that was open then
// may have a piece that a worker had begun, and in the child close() would wait for it for ever. A program
// that may fork (Python's) therefore closes its rounds before each of its calls returns.
//
// Not here: what the pieces compute; the pool and its wake (pools/block_pool.hpp); when a group is worth
// its cores (ADR-0012 7). Nothing of this is built for the Cortex-M7, which has one thread.

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <span>

#include "bdsm/config.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/rt/denormal.hpp"
#include "bdsm/rt/executor.hpp"
#include "bdsm/rt/sync.hpp"

#if !defined(BDSM_EMBEDDED)
namespace bdsm::rt {

// ===========================================================================================================
// What a round consists of
// ===========================================================================================================

/// Runs one piece on `participant` (0: the caller): `piece` is a group's number for prepare and finish, a
/// unit's for unit, counted through all groups, and 0 for the join. Never depends on the wait policy, so
/// every pool runs the same machine code.
using PieceFn = void (*)(void* ctx, int piece, int participant) noexcept BDSM_NONBLOCKING;
/// A number that belongs to a piece (plan time).
using PieceNumberFn = int (*)(const void* ctx, int piece) noexcept;

/// The work of every round, fixed when the job is built.
struct AheadSpec {
  void* ctx = nullptr;               ///< handed to every function below
  PieceFn prepare = nullptr;         ///< of a group, before its units
  PieceFn unit = nullptr;            ///< one unit
  PieceFn finish = nullptr;          ///< of a group, after its units
  PieceFn join = nullptr;            ///< after the last group
  int groups = 0;                    ///< how many groups, at least 1
  PieceNumberFn units_of = nullptr;  ///< how many units group g has, at least 1
  PieceNumberFn cost_of = nullptr;   ///< what unit p costs, at least 1 in any measure: for equal shares
  int max_participants = 1;          ///< the most that may run a round, the caller among them
  bool in_order = false;             ///< a group's pieces only after the finish of the group before it
};

// ===========================================================================================================
// The job
// ===========================================================================================================

/// A round's open word, and on the same granule what whoever has a unit of the round needs to know of its
/// caller.
struct alignas(kSharingGranule) OpenWord {
  std::atomic<Ticket> ticket{0};  ///< the round, and in how many shares it is cut
  std::uint64_t fp_control = 0;   ///< the caller's floating-point control (fp_control_copy); written first
};
static_assert(sizeof(OpenWord) == kSharingGranule);

/// The tests' way to begin near the end of the counts' 32 bits (test_ahead_job.cpp).
struct AheadJobTestAccess;

/// One such job (the overview). Life cycle: init(arena, spec) and bind<Wait>(executor) at plan time; then, on
/// one thread, the caller's, open(P) and as many close(), at most kDepth of them behind; unbind() off the
/// audio thread and between two rounds. The destructor may also come while rounds are open: it waits for the
/// workers to leave, and nobody will ask for the results. It owns no memory: its arena must outlive it, and
/// so must its executor (or an unbind()).
class AheadJob {
 public:
  static constexpr int kMaxUnits = 0xFFFF;     ///< a cursor's bits for the unit
  static constexpr int kMaxParticipants = 64;  ///< as JobPlan's
  static constexpr int kDepth = 2;             ///< rounds that may be open at the same time

  /// Not ready: open() refuses.
  AheadJob() noexcept = default;
  /// Neither copyable nor movable: the workers hold its address.
  AheadJob(const AheadJob&) = delete;
  AheadJob& operator=(const AheadJob&) = delete;
  /// Waits until no worker is inside the job (Executor::quiesce), and lets them go. Off the audio thread.
  ~AheadJob() { unbind(); }

  // =========================================================================================================
  // Plan time
  // =========================================================================================================

  /// The arena bytes that init() takes for s; 0 for a spec that it would refuse.
  [[nodiscard]] static std::size_t required_bytes(const AheadSpec& s) noexcept {
    return units_in(s) > 0 ? bytes_of(s, units_in(s)) : 0;
  }
  /// The same for a spec with so many groups, units in all of them and participants, for whoever knows only
  /// that yet. Enough also for groups that follow each other.
  [[nodiscard]] static std::size_t required_bytes(int groups, int units, int max_participants) noexcept {
    AheadSpec s;
    s.groups = groups, s.max_participants = max_participants;
    return bytes_of(s, units);
  }

  /// Build the job that spec describes; an earlier one's executor is let go first. invalid_argument for a
  /// missing function, a number out of its range, or more than kMaxUnits units; out_of_memory for an arena
  /// too small. Either leaves it unusable (ready() is false).
  Status init(Arena& arena, const AheadSpec& spec) noexcept {
    unbind();
    ready_ = false;
    const int units = units_in(spec);
    if (units == 0) return Status::invalid_argument;
    each_array(spec, units,
               [&arena]<class T>(std::span<T>& x, std::size_t n) noexcept { x = arena.alloc<T>(n); });
    if (arena.failed()) return Status::out_of_memory;
    spec_ = spec;
    for (int g = 0, p = 0; g < spec.groups; ++g) {
      units_in_[at(g)] = spec.units_of(spec.ctx, g);
      for (const int end = p + units_in_[at(g)]; p < end; ++p) group_of_[at(p)] = g;
    }
    for (int n = 1; n <= most_shares(spec); ++n) cut(n);
    start_over();
    ready_ = true;
    return Status::ok;
  }

  /// The rounds from now on go to ex's workers too; Wait is ex's wait policy. An earlier executor is let go
  /// first. not_ready before init(). Off the audio thread, between two rounds.
  template <WaitPolicy Wait>
  Status bind(Executor& ex) noexcept {
    static_assert(!Wait::kSerial, "a job of one participant needs no executor");
    if (!ready_) return Status::not_ready;
    unbind();
    executor_ = &ex;
    enter_ = &AheadJob::enter<Wait>;
    close_ = &AheadJob::close_round<Wait>;
    return Status::ok;
  }
  /// The rounds from now on go to the workers of `first`, one unit at a time, whenever `first` has none for
  /// them (the overview, "Two jobs for one group"), until either job is unbound. What this one was bound to
  /// is let go first. not_ready before init(), and for a job that is not bound itself; invalid_argument for
  /// one that has a job behind it already, or stands behind another. Off the audio thread, between two rounds
  /// of both.
  Status bind_behind(AheadJob& first) noexcept {
    if (!ready_ || first.executor_ == nullptr) return Status::not_ready;
    if (&first == this || first.behind_ != nullptr || first.first_ != nullptr)
      return Status::invalid_argument;
    unbind();
    first.quiesce();
    executor_ = first.executor_, enter_ = first.enter_, close_ = first.close_;
    first_ = &first;
    first.behind_ = this;
    return Status::ok;
  }
  /// Wait until no worker is inside the job. Off the audio thread.
  void quiesce() noexcept {
    if (executor_ != nullptr) executor_->quiesce();
  }
  /// Let the executor go, and with it a job behind this one: the caller then does every round alone. Off the
  /// audio thread, between two rounds.
  void unbind() noexcept {
    quiesce();
    if (first_ != nullptr) first_->behind_ = nullptr;
    if (behind_ != nullptr) behind_->alone();
    alone();
  }

  /// init() has succeeded (and no later one failed).
  [[nodiscard]] bool ready() const noexcept { return ready_; }
  /// The first unit of share s when there are n (s = n: the end of the last). Shares follow each other. In
  /// order there is one share only.
  [[nodiscard]] int share_begin(int n, int s) const noexcept { return share_[place_of(n) + at(s)]; }

  // =========================================================================================================
  // A round: the caller's side
  // =========================================================================================================

  /// The inputs are there: a new round is open to the caller's workers 1, ..., participants - 1, who begin it
  /// when the round before it is done. (A worker that is still at that one goes on to this one, whoever it
  /// was opened for.) Its pieces run under the floating-point control that the caller has now. Refused,
  /// changing nothing: before init() or while kDepth rounds are open (not_ready); participants out of its
  /// range (invalid_argument). Otherwise the round is open, and the answer is ask()'s: whatever it says,
  /// close() will see to it that the round is done.
  Status open(int participants) noexcept BDSM_NONBLOCKING {
    if (!ready_ || open_rounds() == kDepth) return Status::not_ready;
    if (participants < 1 || participants > spec_.max_participants) return Status::invalid_argument;
    const int shares = shares_for(spec_, participants);
    const Ticket r = ++opened_;
    // The control and the cursors before the open word, whose release hands them on.
    OpenWord& word = open_word(r);
    word.fp_control = fp_control_copy();
    for (int s = 0; s < shares; ++s)
      cursor(r, s).ticket.store(place(r, share_begin(shares, s)), std::memory_order_relaxed);
    word.ticket.store(r << kShareBits | static_cast<Ticket>(shares), std::memory_order_release);
    return ask(participants);
  }

  /// Offer the open rounds to the workers, again if their pool has begun a new block since open(). The
  /// executor's answer (Executor::run); ok if there is nobody to ask, not_ready if no round is open,
  /// invalid_argument for participants out of its range.
  Status ask(int participants) noexcept BDSM_NONBLOCKING {
    if (!is_open()) return Status::not_ready;
    if (participants < 1 || participants > spec_.max_participants) return Status::invalid_argument;
    if (executor_ == nullptr || participants == 1) return Status::ok;
    AheadJob* const asked = first_ != nullptr ? first_ : this;
    return executor_->run(Job{enter_, asked, JobKind::ahead, fp_control_copy()}, participants);
  }

  /// The result of the oldest open round is needed: whatever nobody has taken of it is done here, then the
  /// pieces under way are waited for. Without an open round, nothing.
  void close() noexcept BDSM_NONBLOCKING {
    if (!is_open()) return;
    ++closed_;
    left_to_caller_ = is_done(closed_) ? 0 : close_(*this);
  }

  /// How many rounds are open: opened, and not yet closed by the caller.
  [[nodiscard]] int open_rounds() const noexcept BDSM_NONBLOCKING {
    return static_cast<int>(opened_ - closed_);
  }
  /// Whether any is.
  [[nodiscard]] bool is_open() const noexcept BDSM_NONBLOCKING { return opened_ != closed_; }
  /// Every piece of every round so far is done.
  [[nodiscard]] bool done() const noexcept BDSM_NONBLOCKING { return is_done(opened_); }
  /// How many units the caller did itself when it last closed a round: 0 when the workers keep up.
  [[nodiscard]] int left_to_caller() const noexcept { return left_to_caller_; }

 private:
  friend struct AheadJobTestAccess;
  static constexpr unsigned kShareBits = 8;  ///< the open word's bits for the shares
  static constexpr unsigned kUnitBits = 16;  ///< a cursor's for the unit
  static constexpr Ticket kUnitMask = (1U << kUnitBits) - 1;
  static constexpr Ticket kShareMask = (1U << kShareBits) - 1;
  static_assert(kMaxUnits == kUnitMask && kMaxParticipants <= int{kShareMask});

  /// i as an index.
  static constexpr std::size_t at(int i) noexcept { return static_cast<std::size_t>(i); }
  /// Which of the places used in turns is round r's.
  static constexpr std::size_t turn(Ticket r) noexcept { return static_cast<std::size_t>(r % kDepth); }
  /// Round r's open word.
  [[nodiscard]] OpenWord& open_word(Ticket r) const noexcept BDSM_NONBLOCKING { return open_[turn(r)]; }
  /// The cursor of share s in round r.
  [[nodiscard]] TicketWord& cursor(Ticket r, int s) const noexcept BDSM_NONBLOCKING {
    return cursor_[turn(r) * at(most_shares(spec_)) + at(s)];
  }
  /// Round r is done, and with it all before it.
  [[nodiscard]] bool is_done(Ticket r) const noexcept BDSM_NONBLOCKING {
    return done_[0].ticket.load(std::memory_order_acquire) >= r;
  }
  /// A cursor that stands at unit p in round r.
  static constexpr Ticket place(Ticket r, int p) noexcept { return r << kUnitBits | static_cast<Ticket>(p); }

  // -- Building ---------------------------------------------------------------------------------------------

  /// All units of a spec that init() takes; 0 for one that it refuses.
  static int units_in(const AheadSpec& s) noexcept {
    if (s.prepare == nullptr || s.unit == nullptr || s.finish == nullptr || s.join == nullptr ||
        s.units_of == nullptr || s.cost_of == nullptr)
      return 0;
    if (s.groups < 1 || s.groups > kMaxUnits || s.max_participants < 1 ||
        s.max_participants > kMaxParticipants)
      return 0;
    int units = 0;
    for (int g = 0; g < s.groups; ++g) {
      const int n = s.units_of(s.ctx, g);
      if (n < 1 || n > kMaxUnits - units) return 0;
      units += n;
    }
    for (int p = 0; p < units; ++p)
      if (s.cost_of(s.ctx, p) < 1) return 0;
    return units;
  }
  /// How many shares the units are cut into for so many participants: one for each worker, at least one; a
  /// single one if the groups follow each other, so that its cursor meets them in their order.
  static constexpr int shares_for(const AheadSpec& s, int participants) noexcept {
    return s.in_order || participants < 3 ? 1 : participants - 1;
  }
  /// The most of them.
  static constexpr int most_shares(const AheadSpec& s) noexcept { return shares_for(s, s.max_participants); }
  /// Where the n + 1 places of a cut into n shares begin in share_: behind those of 1, ..., n - 1 shares.
  static constexpr std::size_t place_of(int n) noexcept { return at((n - 1) * (n + 2) / 2); }

  /// op(array, how many) for every array of the job: required_bytes() counts them, init() takes them.
  template <class Op>
  void each_array(const AheadSpec& s, int units, Op&& op) noexcept {
    const std::size_t groups = at(s.groups), shares = at(most_shares(s));
    op(units_in_, groups), op(group_of_, at(units)), op(share_, place_of(most_shares(s) + 1));
    op(done_, std::size_t{1}), op(open_, std::size_t{kDepth}), op(cursor_, kDepth * shares);
    op(preparing_, groups), op(prepared_, groups), op(units_done_, groups), op(groups_done_, std::size_t{1});
    op(progress_, std::size_t{1});
  }
  /// The arena bytes of those arrays, and of a beginning that is not aligned.
  static std::size_t bytes_of(const AheadSpec& s, int units) noexcept {
    std::size_t bytes = Arena::kAlign;
    AheadJob none;  // only the types of its arrays are asked for
    none.each_array(s, units, [&bytes]<class T>(const std::span<T>&, std::size_t n) noexcept {
      bytes += Arena::bytes_for<T>(n);
    });
    return bytes;
  }
  /// Bound to nobody.
  void alone() noexcept {
    executor_ = nullptr, enter_ = nullptr, close_ = &AheadJob::close_round<SpinWait>;
    first_ = behind_ = nullptr;
    caller_ = JobCall{};
  }
  /// The units cut into n shares, each ending where the cost so far is nearest to its part of the whole.
  void cut(int n) noexcept {
    const auto units = static_cast<int>(group_of_.size());
    std::int64_t whole = 0;
    for (int p = 0; p < units; ++p) whole += spec_.cost_of(spec_.ctx, p);
    int* const begin = &share_[place_of(n)];
    std::int64_t so_far = 0;
    int p = 0;
    begin[0] = 0;
    for (int s = 1; s <= n; ++s) {
      // Twice the costs, to compare the middle of a unit with the border in whole numbers.
      for (; p < units; ++p) {
        const std::int64_t cost = spec_.cost_of(spec_.ctx, p);
        if (s < n && (2 * so_far + cost) * n > 2 * whole * s) break;
        so_far += cost;
      }
      begin[s] = p;
    }
  }
  /// No round yet: every word at zero.
  void start_over() noexcept {
    for (std::span<TicketWord> words : {done_, cursor_, preparing_, prepared_})
      for (TicketWord& w : words) w.ticket.store(0, std::memory_order_relaxed);
    for (OpenWord& w : open_) w.ticket.store(0, std::memory_order_relaxed);
    for (std::span<CountWord> counts : {units_done_, groups_done_})
      for (CountWord& c : counts) c.count.store(0, std::memory_order_relaxed);
    opened_ = closed_ = 0;
    left_to_caller_ = 0;
  }

  // -- One participant in one round -------------------------------------------------------------------------

  /// A thread's part in a round, with its executor's wait policy. A worker's lasts for one call of the job
  /// function, the caller's for one close().
  template <WaitPolicy Wait>
  class Participant {
   public:
    /// Participant call.participant of job j.
    Participant(AheadJob& j, const JobCall& call) noexcept : j_(j), call_(call), wait_(call.wait_ctx) {}

    /// A worker's part: units of the round that is under way until none is left to take, and then of the next
    /// one, if that is open by then; not of a third (the overview: how long a worker stays). It may be a
    /// later round than the one that the worker was called for: then it helps there, and finds nothing to do
    /// when its call for that round comes. While there is nothing to take here, or not yet, a unit of
    /// `behind`, if there is such a job; and then another look.
    void help(Participant* behind) noexcept BDSM_NONBLOCKING {
      Ticket r = under_way();
      for (const Ticket last = r + kDepth - 1;;) {
        const int shares = shares_of(r);
        if (r > last && shares > 0) break;  // the pool has been asked for this one: it calls again
        if (shares > 0 && !take_units(r, shares, first_of(shares))) break;
        // Whether there is something to take here again: round r itself, or the one after its end.
        const auto wanted = [this, r, shares]() noexcept {
          return shares == 0 ? shares_of(r) > 0 : j_.is_done(r) && shares_of(r + 1) > 0;
        };
        if (behind == nullptr || !behind->one_unit(wanted)) {
          if (shares == 0 || r == last || shares_of(r + 1) == 0) break;  // no round waits for this one's end
          wait_until_done(r);
        }
        if (j_.is_done(r)) ++r;
      }
      leave_fp();
    }

    /// The caller's part, when it needs the result of the round that it has just closed: what is left of the
    /// units, then the wait for what the workers have begun. Returns how many units it did.
    int close() noexcept BDSM_NONBLOCKING {
      const Ticket r = j_.closed_;
      const int shares = shares_of(r);
      (void)take_units(r, shares, shares - 1);
      leave_fp();
      wait_until_done(r);
      return taken_;
    }

   private:
    /// The round that is under way, or will be next.
    [[nodiscard]] Ticket under_way() const noexcept BDSM_NONBLOCKING {
      return j_.done_[0].ticket.load(std::memory_order_acquire) + 1;
    }
    /// The share that a worker begins with, of so many.
    [[nodiscard]] int first_of(int shares) const noexcept BDSM_NONBLOCKING {
      return (call_.participant - 1) % shares;
    }
    /// In how many shares round r has been opened; 0 if it has not, or if it is long over and a later one has
    /// its place.
    [[nodiscard]] int shares_of(Ticket r) const noexcept BDSM_NONBLOCKING {
      const Ticket open = j_.open_word(r).ticket.load(std::memory_order_acquire);
      return open >> kShareBits == r ? static_cast<int>(open & kShareMask) : 0;
    }
    /// Until every piece of round r is done, of which none is left to take.
    void wait_until_done(Ticket r) noexcept BDSM_NONBLOCKING {
      wait_.wait_for(
          site(Switch::wait_count, -1, -1, false), [this, r]() noexcept { return j_.is_done(r); },
          j_.progress_[0]);
    }
    /// Whether the units of group g may be taken in round r, which is under way: at any time, or in order
    /// when every group before it is finished. What those have left is this thread's to read then.
    [[nodiscard]] bool has_turn(Ticket r, int g) const noexcept BDSM_NONBLOCKING {
      if (!j_.spec_.in_order || g == 0) return true;
      const auto before = static_cast<std::uint32_t>(r - 1) * static_cast<std::uint32_t>(j_.spec_.groups);
      return j_.groups_done_[0].count.load(std::memory_order_acquire) - before >=
             static_cast<std::uint32_t>(g);
    }
    /// Until they may be, or `wanted` says that the thread has something else to do. Every unit before them
    /// has been taken by somebody.
    template <class Wanted>
    void wait_for_turn(Ticket r, int g, const Wanted& wanted) noexcept BDSM_NONBLOCKING {
      wait_.wait_for(
          site(Switch::wait_count, g, -1, false),
          [this, r, g, &wanted]() noexcept { return has_turn(r, g) || wanted(); }, j_.progress_[0]);
    }
    /// Units of round r, whose turn it is, share by share from `first` on, until every cursor is at its end.
    /// A unit that the policy passes over (a test's) is met again in the next turn. False if the policy
    /// sends the worker away.
    bool take_units(Ticket r, int shares, int first) noexcept BDSM_NONBLOCKING {
      for (bool passed_over = true; passed_over;) {
        passed_over = false;
        for (int i = 0, s = first; i < shares; ++i, s = s + 1 < shares ? s + 1 : 0) {
          for (int p = next_of(r, shares, s); p >= 0; p = next_of(r, shares, s)) {
            const int g = j_.group_of_[at(p)];
            if (!has_turn(r, g)) wait_for_turn(r, g, []() noexcept { return false; });
            const ClaimAdvice advice = wait_.before_claim(site(Switch::claim_unit, g, p, false));
            if (advice == ClaimAdvice::leave && call_.participant != 0) return false;
            if (advice == ClaimAdvice::skip) {
              passed_over = true;
              break;
            }
            if (claim(r, s, p)) run(r, p);
          }
        }
      }
      return true;
    }
    /// One unit of the round under way, for a worker of another job; it is back under its own floating-point
    /// control then. None whose group somebody is preparing: whoever took it would have to wait. If the next
    /// unit's turn is still to come (groups in order), it waits for that, but no longer than until the other
    /// job wants the worker back (`wanted`). True: look again, there and here. False: there is no unit.
    template <class Wanted>
    bool one_unit(const Wanted& wanted) noexcept BDSM_NONBLOCKING {
      const Ticket r = under_way();
      const int shares = shares_of(r);
      for (int i = 0, s = shares > 0 ? first_of(shares) : 0; i < shares; ++i, s = s + 1 < shares ? s + 1 : 0)
        for (int p = next_of(r, shares, s); p >= 0; p = next_of(r, shares, s)) {
          const std::size_t g = at(j_.group_of_[at(p)]);
          if (j_.prepared_[g].ticket.load(std::memory_order_relaxed) < r &&
              j_.preparing_[g].ticket.load(std::memory_order_relaxed) >= r)
            break;
          if (!has_turn(r, static_cast<int>(g))) {
            wait_for_turn(r, static_cast<int>(g), wanted);
            if (wanted()) return true;
          }
          const ClaimAdvice advice =
              wait_.before_claim(site(Switch::claim_unit, static_cast<int>(g), p, false));
          if (advice == ClaimAdvice::leave) return false;
          if (advice == ClaimAdvice::skip) break;
          if (!claim(r, s, p)) continue;
          run(r, p);
          leave_fp();
          return true;
        }
      return false;
    }
    /// Unit p of round r, at which share s's cursor stood, is this thread's.
    bool claim(Ticket r, int s, int p) noexcept BDSM_NONBLOCKING {
      Ticket here = place(r, p);
      return j_.cursor(r, s).ticket.compare_exchange_strong(here, here + 1, std::memory_order_acq_rel,
                                                            std::memory_order_relaxed);
    }
    /// The unit at which share s's cursor stands in round r; -1 at the share's end, or when the round is
    /// over.
    [[nodiscard]] int next_of(Ticket r, int shares, int s) const noexcept BDSM_NONBLOCKING {
      const Ticket w = j_.cursor(r, s).ticket.load(std::memory_order_acquire);
      const int p = static_cast<int>(w & kUnitMask);
      return w >> kUnitBits == r && p < j_.share_begin(shares, s + 1) ? p : -1;
    }

    /// Unit p of round r, which is this thread's; and what its end brings with it.
    void run(Ticket r, int p) noexcept BDSM_NONBLOCKING {
      const AheadSpec& spec = j_.spec_;
      const int g = j_.group_of_[at(p)], who = call_.participant;
      ++taken_;
      enter_fp(r);
      wait_.unit_boundary(site(Switch::unit_begin, g, p, true));
      have_prepared(r, g, p);
      spec.unit(spec.ctx, p, who);
      if (last(j_.units_done_[at(g)], r, j_.units_in_[at(g)])) {
        spec.finish(spec.ctx, g, who);
        const bool all = last(j_.groups_done_[0], r, spec.groups);
        if (all) {
          spec.join(spec.ctx, 0, who);
          j_.done_[0].ticket.store(r, std::memory_order_release);
        }
        if (all || spec.in_order) wait_.signal(j_.progress_[0]);
      }
      wait_.unit_boundary(site(Switch::unit_end, g, p, false));
    }
    /// Group g is prepared for round r: by this thread if it is the first to need it, or after a wait.
    void have_prepared(Ticket r, int g, int p) noexcept BDSM_NONBLOCKING {
      TicketWord& ready = j_.prepared_[at(g)];
      if (ready.ticket.load(std::memory_order_acquire) >= r) return;
      if (try_claim(j_.preparing_[at(g)], r)) {
        j_.spec_.prepare(j_.spec_.ctx, g, call_.participant);
        ready.ticket.store(r, std::memory_order_release);
        wait_.signal(j_.progress_[0]);
        return;
      }
      wait_.wait_for(
          site(Switch::wait_count, g, p, true),
          [&ready, r]() noexcept { return ready.ticket.load(std::memory_order_acquire) >= r; },
          j_.progress_[0]);
    }
    /// One more of the n things of round r is done; true for the last. (The overview: counts are not reset.)
    static bool last(CountWord& done, Ticket r, int n) noexcept BDSM_NONBLOCKING {
      const auto all = static_cast<std::uint32_t>(r) * static_cast<std::uint32_t>(n);
      return done.count.fetch_add(1, std::memory_order_acq_rel) + 1 == all;
    }

    /// Where the participant stands, for its policy.
    [[nodiscard]] SwitchPoint site(Switch what, int group, int unit,
                                   bool holding) const noexcept BDSM_NONBLOCKING {
      return SwitchPoint{what,
                         holding,
                         call_.participant,
                         group,
                         unit,
                         -1,
                         subblock_ticket(call_.generation),
                         call_.generation};
    }
    /// Before a piece of round r, which is this thread's: the round's floating-point control in the place of
    /// the thread's own, so that small numbers are treated alike on every thread (job.hpp's rule R9). The
    /// caller's too: who asks for the energy may close a round that was opened under another control.
    void enter_fp(Ticket r) noexcept BDSM_NONBLOCKING {
      if (under_ == r) return;
      if (under_ == 0) own_ = set_ = read_fp_control();
      under_ = r;
      const std::uint64_t wanted = j_.open_word(r).fp_control;
      if ((set_ & ~kFpStatusFlags) != wanted) write_fp_control(set_ = wanted);
    }
    /// At its end: its own back.
    void leave_fp() noexcept BDSM_NONBLOCKING {
      if (set_ != own_) write_fp_control(own_);
      under_ = 0;
    }

    AheadJob& j_;            ///< the job
    const JobCall call_;     ///< who takes part, and what the executor handed it
    Wait wait_;              ///< its wait policy
    Ticket under_ = 0;       ///< the round whose floating-point control the thread has; 0: still its own
    std::uint64_t own_ = 0;  ///< its own
    std::uint64_t set_ = 0;  ///< what it has now
    int taken_ = 0;          ///< the units it has run
  };

  /// The job function. Participant 0's part comes with close(): here it leaves at once, and only what the
  /// executor handed it is kept, for the waits there.
  template <WaitPolicy Wait>
  static void enter(const JobCall& call) noexcept BDSM_NONBLOCKING {
    if (call.ctx == nullptr || call.kind != JobKind::ahead) return;
    AheadJob& j = *static_cast<AheadJob*>(call.ctx);
    if (call.participant == 0) {
      j.caller_ = call;
      if (j.behind_ != nullptr) j.behind_->caller_ = call;
    } else if (j.behind_ != nullptr) {
      Participant<Wait> behind(*j.behind_, call);
      Participant<Wait>(j, call).help(&behind);
    } else {
      Participant<Wait>(j, call).help(nullptr);
    }
  }
  /// The rest of an open round, under the bound executor's policy: how many units the caller did.
  template <WaitPolicy Wait>
  static int close_round(AheadJob& j) noexcept BDSM_NONBLOCKING {
    return Participant<Wait>(j, j.caller_).close();
  }

  // The plan and the binding: written at plan time, then only read, by every thread.
  AheadSpec spec_;                ///< the pieces
  std::span<int> units_in_;       ///< per group: how many units it has
  std::span<int> group_of_;       ///< per unit: its group
  std::span<int> share_;          ///< for every number of shares n = 1, 2, ...: their n + 1 borders
  Executor* executor_ = nullptr;  ///< whose workers help; null: nobody's
  AheadJob* first_ = nullptr;     ///< the job that this one stands behind ...
  AheadJob* behind_ = nullptr;    ///< ... and the one that stands behind this one
  JobFn enter_ = nullptr;         ///< the job function under its policy
  /// The rest of a round under its policy.
  int (*close_)(AheadJob&) noexcept BDSM_NONBLOCKING = &AheadJob::close_round<SpinWait>;
  bool ready_ = false;  ///< init() has succeeded

  // The words that the threads share (the overview's table).
  std::span<TicketWord> done_;        ///< one: closed
  std::span<OpenWord> open_;          ///< [kDepth]
  std::span<TicketWord> cursor_;      ///< [kDepth][shares]
  std::span<TicketWord> preparing_;   ///< per group
  std::span<TicketWord> prepared_;    ///< per group
  std::span<CountWord> units_done_;   ///< per group
  std::span<CountWord> groups_done_;  ///< one
  std::span<Progress> progress_;      ///< one: what parked waiters sleep on

  // The caller's own, on a granule that no worker reads, because it changes in every round.
  alignas(kSharingGranule) Ticket opened_ = 0;  ///< the last round opened
  Ticket closed_ = 0;                           ///< and the last one closed by the caller
  int left_to_caller_ = 0;                      ///< units of that one that close() did
  JobCall caller_;                              ///< what the executor handed participant 0, for its waits
};

}  // namespace bdsm::rt
#endif  // !BDSM_EMBEDDED
