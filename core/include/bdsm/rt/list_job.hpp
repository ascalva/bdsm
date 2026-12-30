#pragma once
// -- Runtime / ListJob: rounds of work made of lists of units, one list after the other ---------------------
// OBJECT:    a job for work that goes in many short steps, each of which needs all of the one before it, such
//            as a whole piano in blocks of 32 samples. A step is a list of units, which the threads run side
//            by side. Between two lists one thread alone does what has to be done once, and says how long the
//            next list is. The lists that belong together, those of a block, are a round. What does not need
//            each other may go in two rows of lists, side by side.
// INVARIANT: every unit of every list runs exactly once, after everything that stands before its list in its
//            row and before everything that stands behind it. What is done between two lists of a row is done
//            by one thread, while no other is at work in that row. work_until(r) returns only when round r's
//            result is there, and finish() only when every allowed round is done, whoever comes: what no
//            worker has taken the caller does itself. Nobody ever waits for a thread, only for work that a
//            thread has begun. Which thread runs a unit, and when, changes no result, because the units of a
//            list share nothing, nor do the two rows, and all run under the caller's floating-point control.
//            The functions of a round neither allocate nor lock nor call the system (BDSM_NONBLOCKING).
// ENFORCED:  structural (a unit is taken by adding one to a word, which says in the same step which it is);
//            test: test_list_job.cpp (the serial twin's bits and every unit once, in one row and in two, for
//            1 to 8 participants under seeded delays, stops, absences and stragglers, with spinning and with
//            parking waits, also under ThreadSanitizer; small jobs in every order of their steps in which the
//            turn is taken up to 3, 5 or 7 times from a thread that could go on; that the two groups of cores
//            take a list from its two ends; who looks into which row; the floating-point control; how long a
//            worker stays, and that it goes when it is sent home; until when the caller sees the workers in,
//            and that it does not wait there for a thread that is stuck; who waits where; the refusals);
//            static: BDSM_NONBLOCKING, by -Werror=function-effects in the tests wherever the compiler has it.
// SEE:       ahead_job.hpp (its elder sister, whose pieces are fixed when the job is built); job.hpp (the
//            engine's jobs sample by sample); ADR-0003 5.2 to 5.4 (the rules that these protocols follow);
//            sync.hpp (the wait policies); executor.hpp (who calls the job function).
//
// The shape of the work. A block of samples of a piano on its soundboard is a chain of steps:
//
//   strings | bridge | the soundboard, 40 bands of it | their sum | the sound | the strings again | ...
//
// Each consists of a few dozen pieces of some 1 to 5 us that can be done side by side, and none can begin
// before the last one is done to its end. How many pieces a step has depends on what is being played. So a
// list's length is found out just before it begins (NextList), and one thread may do small things on the way:
// add up what the pieces have found, or choose the next step's work.
//
//   begin()   once, on one thread: what comes before the round's first list, and how long that is
//   unit(u)   for u = 0, 1, ... of the open list: in any order, side by side, by whoever takes it
//   next()    once, on one thread, behind each list: what comes in between, and how long the next list is;
//             0: the round is over
//
// Whoever ends a list's last unit does what comes next. That thread is alone then: every unit is done, so
// nobody else is at work.
//
// Two rows. At the end of every list all threads wait for whoever does its last unit, and a piano's block has
// a dozen lists. But not everything in a block needs all that stands before it. As soon as the forces on the
// bridges are known, the microphones can hear them while the soundboard moves on, and neither asks the other
// anything. So a step may open a second row of lists beside the first one (NextList::beside). From then on
// each row goes its own way, with an open list of its own and steps of its own between two lists,
// next_beside() and unit_beside(u) in the second. The round is over when both rows are:
//
//   first row    | strings | bridge | the board  | the board     | the board | the board   |
//   second row                      | the ears | the ears | the ears | the strings again |   round over
//
// Every thread has one of the rows for its own and looks there first. When it finds nothing to take there, it
// helps in the other, and it goes back as soon as its own has work again. So while one row waits for its last
// unit, the other has something to do for those who would wait. Every third thread has the second row for its
// own, the caller among them: what the caller waits for is mostly made there. The others have the first. How
// many have which matters little, for they change over in any case: with two or three of six it is the same
// within a percent. A whole piano on six threads takes 5 to 6% less time with two rows than with one (M2 Pro,
// 2026-12-30).
//
// How a unit is taken. This goes for either row: each has two words of its own, `open` and `left`. A list is
// taken from both of its ends ("Two ends" below says why). The word `open` says how many units the open list
// has, and how many have been asked for at its end and at its beginning:
//
//   open      | how many units, 20 bits | at the end, 22 bits | at the beginning, 22 bits |
//
// Whoever wants a unit adds one to the count of its side. In the same step it learns what the word was
// before: how many units were gone on either side, and so which one it has got, or that none was left. That
// is one access to a line of memory which all threads share, and never a second try, however many want one at
// the same moment. A thread that finds none left reports how many units it has done, by taking them off the
// count `left`. The one that brings this count to zero has ended the list. A thread reports, too, before it
// goes over to the other row. So whatever a list still lacks is being done at this moment.
//
// So a thread that is not there costs nothing: it has taken nothing, and nobody asks after it. One that comes
// late starts in the middle of whatever list is open. Only a thread that the system stops inside a unit, or
// between two lists, keeps the others waiting until it runs again; that no protocol can mend (ADR-0003 5.2).
//
// How a round ends. The word `rows` counts the rows of the round that are not over: one when the round
// begins, and two from the opening of the second row on. Whoever ends a row takes one off. Whoever takes the
// last one off is alone with the whole round, and goes on to the next.
//
// Two ends. A Mac with many fast cores has them in two groups, each with a cache of its own. The units of a
// list come again in every round, and each needs its own numbers. A grand's soundboard has 15 MB of them,
// nearly all that one such cache holds (16 MB on an M2 Pro). If every unit always went to the same group,
// each cache would need only half of them. Nobody has to write down who had what for that. The threads on one
// group take the units from the beginning, those on the other from the end (JobCall::core_group), and they
// meet somewhere in the middle. So only the units there change over now and then. A whole piano on six
// threads takes a seventh less time with it than if all take from the beginning (M2 Pro, 2026-12-28).
//
// The dearest unit first. All threads wait for whoever does the last unit of a list. So it should be a short
// one, and a unit that takes long belongs to the list's beginning. But if all threads are on the group that
// takes from the end, the first unit comes last. Therefore it goes to whoever comes first, from wherever.
// Then the threads end nearly together, however the system has dealt them out to the groups. Reckoned from
// the times of a grand's units, six threads need at most 4% longer for a block from two ends than from one.
//
// The caller's part. Some of a round is needed at once, such as the sound of these 32 samples, and the rest
// of it only for the next round. So one of the steps says when the round's result is there
// (NextList::result). The caller leaves then, in the middle of the round, and the others finish it:
//
//   the caller     | allow(1) | units ... result: away                        | allow(1) | units ...
//   the workers               | units ...        | the rest of the round | . . .         | units ...
//
// It may allow several rounds at once (a host's buffer of 128 samples is four blocks of 32). A round that has
// ended is followed by the next one, if that is allowed, on the same thread and without a pause.
//
// Seeing the workers in. The caller may find that all it needs is there already, and leave at once. But a
// pool lets a worker in only while the caller's block of it is open, and one that has slept takes 10 to 50 us
// to come (pools/block_pool.hpp). If the caller closes the block before that, nobody comes at all, and the
// rounds that it has allowed wait for the next buffer, which then has the work of two. So a caller that
// leaves early does better to stay a little (work_until_joined()): it does units, until all are there whom
// it has called, or one round is over. Who has not come by then will not come.
//
// It stays for the others' sake, and not at any price: its own sound is there, and its host waits for it.
// If a thread has lost its core in the middle of a unit there may be nothing to do for the caller either, and
// those whom it has called may be stuck in the round before, waiting for that same unit. So it waits here as
// a worker does, and its wait policy may send it away (pools/timed_spin.hpp: after a tenth of a millisecond).
//
// Rest. When a round has ended and no other is allowed, the job rests. Whoever ended the round puts down a
// token (`rest`) and goes. To begin the next round is to take the token, which only one thread can. The
// caller takes it when it has allowed a round. But the two may meet: the caller looks for the token just
// before the other one puts it down. So each of them speaks first and looks afterwards, and one of the two at
// least sees what the other has said:
//
//   the caller                          whoever ended round n
//   1. allowed = n + 1                  1. puts the token down
//   2. is the token there? takes it     2. is a round allowed? and is the token there? takes it
//
// Either of them may be stopped by the system between its two steps, for as long as the others need to play
// that round, and more, and to rest again. Then it takes a token which means nothing any more. So whoever has
// taken it looks once more whether a round is waiting. If there is none it puts the token back; and because a
// round may have been allowed just then, it looks again (end_rest()).
//
// The words that the threads share, each alone on its granule (sync.hpp says why):
//
//   word      holds                                    written by                    read by
//   open      a row's open list: its units, and how    who opens a list; takers      who wants a unit
//             many are gone at its two ends
//   left      its units that nobody has reported       who opens a list; reporters   reporters
//   rows      the rows of the round that are not over  who opens the second row;     who ends a row
//                                                      who ends one
//   allowed   how many rounds may be done              the caller                    everybody
//   rest      the token: nobody will begin a round     who puts it down or takes it  the same
//   done      how many rounds are done to their end    who ends a round              everybody
//   result    the last round whose result is there     who is between two lists      the caller
//   came      how many times a worker has come         every worker, as it comes     the caller
//
// Why it is safe:
// - What stands before a list reaches its units by the word `open`: to open a list releases, to add to the
//   word acquires, and the other takers' additions in between do not break that chain. The units' results
//   reach whoever ends the list by `left`, each step of which acquires and releases. So the work's own data
//   need no atomics.
// - What stands before the second row reaches it in the same way, by its own word `open`. What the two rows
//   have done reaches whoever ends the round by `rows`, each step of which acquires and releases too. In
//   between neither may read what the other writes: that is for the work to see to.
// - A thread may come to the word with a list in mind that is long over. It does not matter: what it gets by
//   adding one is a unit of the list that is open now, or none.
// - A thread looks before it adds, so it adds in vain once a list at the most. Neither side's 22 bits ever
//   run over into the bits beside them, therefore: there are four times as many of them as of units.
// - A thread that has done units and not reported them leaves neither the row nor the job. So every list
//   comes to its end.
//
// Who waits, and for what. A worker with nothing to do waits for anything that there may be (wait_work), and
// so does the caller while it only sees the workers in. When the caller needs a result it waits, if nothing
// is left to take, for a unit that another thread has begun (wait_count), some microseconds as a rule. A
// real-time pool times its waits of that kind: a long one means that the other thread has lost its core, and
// the pool then plays with fewer threads for a while (pools/timed_spin.hpp).
//
// How long a worker stays: until the rounds are done that were allowed when it came. Then it goes back to its
// pool, which counts on that: to begin the next buffer with the workers that are there, and to let each of
// them sleep now and then, because macOS takes the real-time class from a thread that computes for a second
// without a rest (ADR-0003 3.7). Nothing is lost by leaving: what has been allowed since is a new job for the
// pool.
//
// Its wait policy may send a worker home before that, when it has waited in vain for long. A unit takes some
// microseconds. If nothing is to be had for some hundreds of them, a thread has lost its core in the middle
// of one, and those who wait hold cores that it could go on with. So they go, one after the other, until it
// does; whoever is left does the rest of these rounds, and the next buffer calls everybody back
// (pools/timed_spin.hpp says who goes when). Only a worker that has nothing to report can be spared.
//
// A fork. A child process has the memory of its parent and none of its threads. A list that was open then may
// have a unit that a worker had begun, and in the child finish() would wait for it for ever. A program that
// may fork (Python's) therefore calls finish() before each of its calls returns.
//
// Not here: what the units compute; which group of cores a thread is on (the executor knows, or says 0 to
// everybody, and then all begin at the beginning); more rows than two, for nobody has needed them. Nothing of
// this is built for the Cortex-M7, which has one thread.

#include <atomic>
#include <cstdint>
#include <initializer_list>

#include "bdsm/config.hpp"
#include "bdsm/rt/denormal.hpp"
#include "bdsm/rt/executor.hpp"
#include "bdsm/rt/sync.hpp"

#if !defined(BDSM_EMBEDDED)
namespace bdsm::rt {

// ===========================================================================================================
// What a round consists of
// ===========================================================================================================

/// What comes after a step between two lists.
struct NextList {
  /// How many units the row's next list has; 0: the row is over, and with its last row the round.
  /// ListJob::kMaxUnits at most: what is beyond them nobody does.
  int units = 0;
  bool result = false;  ///< all that the caller waits for is there (at a round's end it is in any case)
  /// More than 0: the second row begins, and its first list has so many units (the overview, "Two rows").
  /// For the steps of the first row, once in a round at the most; also when that row is over with this step.
  int beside = 0;
};

/// The work of every round.
struct ListSpec {
  /// A step between two lists, on `participant` (0: the caller), while nobody else is at work in its row.
  using StepFn = NextList (*)(void* ctx, int participant) noexcept BDSM_NONBLOCKING;
  /// Unit `unit` of the row's open list, on `participant`. It shares nothing with the other units of its
  /// list, nor with what the other row does.
  using UnitFn = void (*)(void* ctx, int unit, int participant) noexcept BDSM_NONBLOCKING;

  void* ctx = nullptr;       ///< handed to every function below
  StepFn begin = nullptr;    ///< at a round's beginning
  StepFn next = nullptr;     ///< behind every list
  UnitFn unit = nullptr;     ///< one unit
  int max_participants = 1;  ///< the most that may work at the same time, the caller among them
  // The second row's, for work that has one: both of them or neither.
  StepFn next_beside = nullptr;  ///< behind every list of it
  UnitFn unit_beside = nullptr;  ///< one unit of it
};

// ===========================================================================================================
// The job
// ===========================================================================================================

/// One such job (the overview). Life cycle: init(spec) and bind<Wait>(executor) at plan time; then, on one
/// thread, the caller's: allow(), and work_until() or finish(); unbind() off the audio thread. The destructor
/// may also come while rounds are under way: it waits for the workers to leave, and nobody will ask for the
/// results. The executor must outlive it (or an unbind()).
///
/// While rounds are under way the caller writes nothing that they read, and reads of them nothing but results
/// that are there. So what goes into two rounds that are allowed together needs two places.
class ListJob {
 public:
  static constexpr int kMaxParticipants = 64;      ///< as AheadJob's
  static constexpr int kMaxUnits = (1 << 20) - 1;  ///< a list's: the bits that the word `open` has for them

  /// Not ready: allow() refuses.
  ListJob() noexcept = default;
  /// Neither copyable nor movable: the workers hold its address.
  ListJob(const ListJob&) = delete;
  ListJob& operator=(const ListJob&) = delete;
  /// Waits until no worker is inside the job (Executor::quiesce). Off the audio thread.
  ~ListJob() { quiesce(); }

  // =========================================================================================================
  // Plan time
  // =========================================================================================================

  /// The rounds are those of `spec` from now on, and the next one is number 1. What is under way is finished
  /// and an earlier executor let go first. invalid_argument for a missing function, for one of the second
  /// row's without the other, or for max_participants out of 1 .. kMaxParticipants; the job is not ready()
  /// then.
  Status init(const ListSpec& spec) noexcept {
    unbind();
    ready_ = spec.begin != nullptr && spec.next != nullptr && spec.unit != nullptr &&
             (spec.next_beside != nullptr) == (spec.unit_beside != nullptr) && spec.max_participants >= 1 &&
             spec.max_participants <= kMaxParticipants;
    if (!ready_) return Status::invalid_argument;
    spec_ = spec;
    for (Rounds* const count : {&allowed_, &done_, &result_, &came_})
      count->rounds.store(0, std::memory_order_relaxed);
    called_ = 0;
    return Status::ok;
  }
  /// The rounds from now on go to ex's workers too; Wait is ex's wait policy. What is under way is finished
  /// and an earlier executor let go first. not_ready before init(). Off the audio thread.
  template <WaitPolicy Wait>
  Status bind(Executor& ex) noexcept {
    static_assert(!Wait::kSerial, "a job of one participant needs no executor");
    if (!ready_) return Status::not_ready;
    unbind();
    executor_ = &ex;
    enter_ = &ListJob::enter<Wait>;
    caller_part_ = &ListJob::caller_part<Wait>;
    return Status::ok;
  }
  /// Wait until no worker is inside the job. Off the audio thread.
  void quiesce() noexcept {
    if (executor_ != nullptr) executor_->quiesce();
  }
  /// Finish what is under way, and let the executor go: the caller then does every round alone. Off the audio
  /// thread.
  void unbind() noexcept {
    finish();
    quiesce();
    executor_ = nullptr, enter_ = nullptr;
    caller_part_ = &ListJob::caller_part<SpinWait>;
    caller_ = JobCall{};
  }

  /// init() has succeeded (and no later one failed).
  [[nodiscard]] bool ready() const noexcept { return ready_; }

  // =========================================================================================================
  // The caller's side
  // =========================================================================================================

  /// `rounds` more may be done from now on: what they read is there. Begins the first of them if the job
  /// rests, and calls the workers 1, ..., participants - 1. The rounds run under the floating-point control
  /// that the caller has now; if it had another one at the last call, what is under way is finished first.
  ///
  /// Refused, changing nothing: before init() (not_ready); rounds < 1 or participants out of 1 ..
  /// max_participants (invalid_argument). Otherwise the rounds are allowed, and the answer is the executor's
  /// (Executor::run); ok if there is nobody to call. Whatever it says, work_until() and finish() will see to
  /// it that the rounds are done.
  Status allow(int rounds, int participants) noexcept BDSM_NONBLOCKING {
    if (!ready_) return Status::not_ready;
    if (rounds < 1 || participants < 1 || participants > spec_.max_participants)
      return Status::invalid_argument;
    if (const std::uint64_t mine = fp_control_copy(); mine != fp_control_) {
      finish();
      fp_control_ = mine;  // nobody reads it while no round is under way
    }
    allowed_.rounds.fetch_add(static_cast<std::uint64_t>(rounds), std::memory_order_seq_cst);
    // The round begins before the workers are called: an executor may be one that comes back only when its
    // workers have left, such as a host's own pool, and they would wait for the round for ever.
    caller_part_(*this, Until::begun, 0);
    called_ = came_.rounds.load(std::memory_order_relaxed);
    if (executor_ == nullptr || participants == 1) return Status::ok;
    // Before the call, in which they may come already.
    called_ += static_cast<std::uint64_t>(participants - 1);
    const Status s = executor_->run(Job{enter_, this, JobKind::ahead, fp_control_}, participants);
    if (s != Status::ok) called_ = 0;  // nobody comes
    return s;
  }
  /// Round r's result is needed (the first round is number 1): the caller works with the others until it is
  /// there. invalid_argument for a round that has not been allowed.
  Status work_until(std::uint64_t r) noexcept BDSM_NONBLOCKING {
    if (r > allowed()) return Status::invalid_argument;
    if (!has_result(r)) caller_part_(*this, Until::result, r);
    return Status::ok;
  }
  /// The caller works with the others until as many have come as the last allow() has called, or until round
  /// r is done to its end if that is sooner, or until its wait policy sends it away, because it has had
  /// nothing to do for a while (the overview, "Seeing the workers in"). Nothing if nobody was called.
  /// invalid_argument for a round that has not been allowed.
  Status work_until_joined(std::uint64_t r) noexcept BDSM_NONBLOCKING {
    if (r > allowed()) return Status::invalid_argument;
    if (!all_have_come() && !is_done(r)) caller_part_(*this, Until::joined, r);
    return Status::ok;
  }
  /// The caller works with the others until every allowed round is done to its end. Then nothing is under
  /// way, and all that the rounds have left is the caller's to read and to change.
  void finish() noexcept BDSM_NONBLOCKING {
    if (!done()) caller_part_(*this, Until::done, allowed());
  }

  /// How many rounds have been allowed so far, and so the last one's number.
  [[nodiscard]] std::uint64_t allowed() const noexcept BDSM_NONBLOCKING {
    return allowed_.rounds.load(std::memory_order_relaxed);
  }
  /// Round r's result is there, for the caller to read.
  [[nodiscard]] bool has_result(std::uint64_t r) const noexcept BDSM_NONBLOCKING {
    return result_.rounds.load(std::memory_order_acquire) >= r;
  }
  /// Every allowed round is done to its end.
  [[nodiscard]] bool done() const noexcept BDSM_NONBLOCKING { return is_done(allowed()); }

 private:
  // The word `open`: at the bottom how many units are gone at the list's beginning, above that how many at
  // its end, and on top how many it has.
  static constexpr unsigned kSideBits = 22;                                        ///< for either side
  static constexpr std::uint64_t kSideMask = (std::uint64_t{1} << kSideBits) - 1;  ///< which are these
  static constexpr std::uint64_t kOneAtEnd = std::uint64_t{1} << kSideBits;        ///< one unit at the end
  // The rows of a round, as the numbers that stand for them.
  static constexpr int kFirst = 0;   ///< the one that every round has
  static constexpr int kBeside = 1;  ///< the second
  static constexpr int kRows = 2;    ///< how many there are

  /// The words `open` and `left` of a row.
  struct alignas(kSharingGranule) Units {
    std::atomic<std::uint64_t> units{0};
  };
  /// The word `rows`: 1 while no round is under way, for the next one begins with one row.
  struct alignas(kSharingGranule) RowsLeft {
    std::atomic<int> rows{1};
  };
  /// The words `allowed`, `done`, `result` and `came`, which only grow.
  struct alignas(kSharingGranule) Rounds {
    std::atomic<std::uint64_t> rounds{0};
  };
  /// The word `rest`.
  struct alignas(kSharingGranule) Token {
    std::atomic<bool> there{true};
  };

  /// Round r is done to its end, and with it all before it.
  [[nodiscard]] bool is_done(std::uint64_t r) const noexcept BDSM_NONBLOCKING {
    return done_.rounds.load(std::memory_order_acquire) >= r;
  }
  /// As many workers have come since the last allow() as it has called; one that comes twice counts twice.
  /// For the caller. Relaxed: nothing but the caller's own leaving hangs on it.
  [[nodiscard]] bool all_have_come() const noexcept BDSM_NONBLOCKING {
    return came_.rounds.load(std::memory_order_relaxed) >= called_;
  }

  // -- The open list of a row -------------------------------------------------------------------------------

  /// How many units had been asked for at the list's beginning when the word `open` was `word`,
  static constexpr std::uint64_t at_beginning(std::uint64_t word) noexcept { return word & kSideMask; }
  /// how many at its end,
  static constexpr std::uint64_t at_end(std::uint64_t word) noexcept {
    return (word >> kSideBits) & kSideMask;
  }
  /// how many it has,
  static constexpr std::uint64_t in_list(std::uint64_t word) noexcept { return word >> (2 * kSideBits); }
  /// and whether one was left then.
  static constexpr bool has_free(std::uint64_t word) noexcept {
    return at_beginning(word) + at_end(word) < in_list(word);
  }
  /// There is a unit in the row's open list that nobody has taken.
  [[nodiscard]] bool any_free(int row) const noexcept BDSM_NONBLOCKING {
    return has_free(open_[row].units.load(std::memory_order_relaxed));
  }
  /// Takes the next unit of the row that nobody has, from its list's end or from its beginning: its number,
  /// or -1 if there is none. As long as nobody has taken the first unit, that is the next for everybody (the
  /// overview, "The dearest unit first"). Several may see that at the same moment: then the others get those
  /// behind it.
  int take(int row, bool from_end) noexcept BDSM_NONBLOCKING {
    const std::uint64_t now = open_[row].units.load(std::memory_order_relaxed);
    if (!has_free(now)) return -1;
    if (at_beginning(now) == 0) from_end = false;
    const std::uint64_t one = from_end ? kOneAtEnd : 1;
    const std::uint64_t was = open_[row].units.fetch_add(one, std::memory_order_acquire);
    if (!has_free(was)) return -1;
    return static_cast<int>(from_end ? in_list(was) - 1 - at_end(was) : at_beginning(was));
  }
  /// The calling thread has done `units` units of the row's open list. True: with them all are done.
  bool report(int row, int units) noexcept BDSM_NONBLOCKING {
    const auto n = static_cast<std::uint64_t>(units);
    return left_[row].units.fetch_sub(n, std::memory_order_acq_rel) == n;
  }
  /// Opens a list of `units` units in the row, 1 or more, of which kMaxUnits count: with more of them the
  /// word would say something else, and everybody would wait for ever. For the thread that has ended the
  /// row's last one, or that begins the row.
  void open(int row, int units) noexcept BDSM_NONBLOCKING {
    const auto n = static_cast<std::uint64_t>(units < kMaxUnits ? units : kMaxUnits);
    left_[row].units.store(n, std::memory_order_relaxed);  // the word below hands it on
    open_[row].units.store(n << (2 * kSideBits), std::memory_order_release);
  }
  /// The calling thread has ended a row of the round. True: it was the last one, so the round is over, and
  /// the thread is alone with the job.
  bool end_row() noexcept BDSM_NONBLOCKING {
    if (rows_.rows.fetch_sub(1, std::memory_order_acq_rel) != 1) return false;
    rows_.rows.store(1, std::memory_order_relaxed);  // the next round's first row; its list hands it on
    return true;
  }

  // -- One participant --------------------------------------------------------------------------------------

  /// A thread's part in the job, with its executor's wait policy. A worker's lasts for one call of the job
  /// function, the caller's for one allow(), work_until(), work_until_joined() or finish().
  template <WaitPolicy Wait>
  class Participant {
   public:
    /// Participant call.participant of job j. `may_go`: its wait policy may send it away. Every other group
    /// of cores works from the lists' ends, and every third participant has the second row for its own.
    Participant(ListJob& j, const JobCall& call, bool may_go) noexcept
        : j_(j),
          call_(call),
          wait_(call.wait_ctx),
          may_go_(may_go),
          from_end_(call.core_group % 2 != 0),
          home_(call.participant % 3 == 0 ? kBeside : kFirst) {}

    /// A worker says that it is here (the caller may be waiting for that).
    void come() noexcept BDSM_NONBLOCKING {
      j_.came_.rounds.fetch_add(1, std::memory_order_relaxed);
      wait_.signal(j_.progress_);
    }
    /// Units of whatever lists are open, and what comes behind a list if this thread ends it, until enough()
    /// says so, or until the policy sends away a thread that may go. Leaves nothing unreported.
    template <class Enough>
    void work(const Enough& enough) noexcept BDSM_NONBLOCKING {
      int row = home_;  // where it is at work,
      int units = 0;    // and units of the open list there, done and not reported yet
      for (;;) {
        // 1. In which row: its own if there is something, else the other. In the other it stays with the list
        //    that it has begun, until there is something in its own again.
        if (units == 0) row = j_.any_free(home_) ? home_ : kRows - 1 - home_;
        const bool back = units > 0 && row != home_ && j_.any_free(home_);
        // 2. A unit.
        if (!back && !enough() && j_.any_free(row)) {
          const ClaimAdvice advice = wait_.before_claim(site(Switch::claim_unit, -1, units > 0));
          // Whoever has something to report stays, whatever the policy says: else the list would never end.
          if (advice == ClaimAdvice::leave && units == 0 && may_go_) break;
          if (advice == ClaimAdvice::skip) continue;
          if (const int u = j_.take(row, from_end_); u >= 0) {
            run(row, u);
            ++units;
            continue;
          }
        }
        // 3. None: what it has done there is reported, and whoever has ended the list goes on in that row.
        if (units > 0) {
          const bool all = j_.report(row, units);
          units = 0;
          if (all) go_on(row, step(row == kFirst ? j_.spec_.next : j_.spec_.next_beside));
        } else if (enough() || !wait(enough)) {
          break;
        }
      }
      leave_fp();
    }
    /// Begins the round that has just been allowed, if the job rests; else somebody else will.
    void begin() noexcept BDSM_NONBLOCKING {
      if (end_rest()) go_on(kFirst, step(j_.spec_.begin));
      leave_fp();
    }

   private:
    /// Waits until there is a unit to take in either row, or enough() says so. False: the policy sends this
    /// thread away, which has waited in vain for long (the overview, "How long a worker stays"). A thread
    /// that may go waits for work, and the caller that needs a result for the others' units.
    template <class Enough>
    bool wait(const Enough& enough) noexcept BDSM_NONBLOCKING {
      const auto something = [this, &enough]() noexcept {
        return j_.any_free(kFirst) || j_.any_free(kBeside) || enough();
      };
      wait_.wait_for(site(may_go_ ? Switch::wait_work : Switch::wait_count, -1, false), something,
                     j_.progress_);
      return !may_go_ || something() ||
             wait_.before_claim(site(Switch::claim_unit, -1, false)) != ClaimAdvice::leave;
    }
    /// The calling thread is alone in `row`, and `then` is what follows there: on to the row's next list, or
    /// to its end. If it was the round's last row, over as many rounds' ends as there are on the way, or to a
    /// rest.
    void go_on(int row, NextList then) noexcept BDSM_NONBLOCKING {
      for (;;) {
        // 1. The second row begins. It counts before anybody can end it, or this row.
        if (row == kFirst && then.beside > 0 && j_.spec_.unit_beside != nullptr) {
          j_.rows_.rows.store(kRows, std::memory_order_relaxed);  // the lists' words hand it on
          open(kBeside, then.beside);
        }
        // 2. The row goes on, or is over. Whoever ends the other one then goes on from there.
        if (then.result) say_result();
        if (then.units > 0) return open(row, then.units);
        if (!j_.end_row()) return;
        // 3. The round is over: the next one, now or later.
        say_result();
        j_.done_.rounds.store(under_way(), std::memory_order_release);
        if (!a_round_waits()) {
          put_down_token();
          if (!a_round_waits() || !end_rest()) return;
        }
        row = kFirst, then = step(j_.spec_.begin);
      }
    }
    /// Opens a list in the row, for everybody.
    void open(int row, int units) noexcept BDSM_NONBLOCKING {
      j_.open(row, units);
      wait_.signal(j_.progress_);
    }
    /// The number of the round under way, for a thread that is alone in one of its rows.
    [[nodiscard]] std::uint64_t under_way() const noexcept BDSM_NONBLOCKING {
      return j_.done_.rounds.load(std::memory_order_relaxed) + 1;
    }
    /// Its result is there, for the caller.
    void say_result() noexcept BDSM_NONBLOCKING {
      j_.result_.rounds.store(under_way(), std::memory_order_release);
      wait_.signal(j_.progress_);
    }
    /// A round is allowed that nobody has begun. Only whoever is alone with the job, or has the token, can
    /// rely on that; to others it is a hint.
    [[nodiscard]] bool a_round_waits() const noexcept BDSM_NONBLOCKING {
      return j_.allowed_.rounds.load(std::memory_order_seq_cst) >
             j_.done_.rounds.load(std::memory_order_relaxed);
    }
    /// The job rests: whoever takes the token next begins a round. The caller may allow one just before that
    /// and not find the token: so whoever puts it down looks once more afterwards.
    void put_down_token() noexcept BDSM_NONBLOCKING {
      others_may_run();
      j_.rest_.there.store(true, std::memory_order_seq_cst);
      wait_.signal(j_.progress_);
    }
    /// Takes the token if it is there. True: a round is waiting, and the calling thread has to begin it, for
    /// nobody else will. False: there is nothing to begin, or somebody else has the token and sees to it.
    bool end_rest() noexcept BDSM_NONBLOCKING {
      for (;;) {
        others_may_run();
        if (!j_.rest_.there.exchange(false, std::memory_order_seq_cst)) return false;
        others_may_run();
        if (a_round_waits()) return true;
        // The others have done it while this thread was away, and rest again.
        put_down_token();
        if (!a_round_waits()) return false;
      }
    }
    /// Nothing. Between two steps of the token's protocol, where others may slip in: a test's policy can hand
    /// over to them here (test_list_job.cpp goes through the orders of these steps).
    void others_may_run() noexcept BDSM_NONBLOCKING { wait_.signal(j_.progress_); }

    /// A step between two lists.
    NextList step(ListSpec::StepFn f) noexcept BDSM_NONBLOCKING {
      enter_fp();
      return f(j_.spec_.ctx, call_.participant);
    }
    /// Unit u of the row's open list, which this thread has taken.
    void run(int row, int u) noexcept BDSM_NONBLOCKING {
      enter_fp();
      wait_.unit_boundary(site(Switch::unit_begin, u, true));
      (row == kFirst ? j_.spec_.unit : j_.spec_.unit_beside)(j_.spec_.ctx, u, call_.participant);
      wait_.unit_boundary(site(Switch::unit_end, u, true));
    }

    /// Where the participant stands, for its policy. holding: the open list cannot end without it.
    [[nodiscard]] SwitchPoint site(Switch what, int unit, bool holding) const noexcept BDSM_NONBLOCKING {
      return SwitchPoint{what,
                         holding,
                         call_.participant,
                         -1,
                         unit,
                         -1,
                         subblock_ticket(call_.generation),
                         call_.generation};
    }
    /// Before any piece of the work: the job's floating-point control in the place of the thread's own, so
    /// that small numbers are treated alike on every thread (job.hpp's rule R9). On the caller too: it may
    /// ask for a result under another control than the one that it had in allow().
    void enter_fp() noexcept BDSM_NONBLOCKING {
      if (in_ && under_ == j_.fp_control_) return;
      if (!in_) own_ = set_ = read_fp_control();
      in_ = true;
      under_ = j_.fp_control_;
      if ((set_ & ~kFpStatusFlags) != under_) write_fp_control(set_ = under_);
    }
    /// At the end of the thread's part: its own back.
    void leave_fp() noexcept BDSM_NONBLOCKING {
      if (set_ != own_) write_fp_control(own_);
      in_ = false;
    }

    ListJob& j_;               ///< the job
    const JobCall call_;       ///< who takes part, and what the executor handed it
    Wait wait_;                ///< its wait policy
    const bool may_go_;        ///< the policy may send it away: nobody and nothing waits for it
    const bool from_end_;      ///< it takes its units from the lists' ends (the overview, "Two ends")
    const int home_;           ///< the row that it looks into first (the overview, "Two rows")
    bool in_ = false;          ///< the thread has the job's floating-point control now, not its own
    std::uint64_t under_ = 0;  ///< ... which was this one
    std::uint64_t own_ = 0;    ///< its own
    std::uint64_t set_ = 0;    ///< what its register holds now
  };

  /// The job function. Participant 0's part comes with work_until() and finish(): here it leaves at once, and
  /// only what the executor handed it is kept, for its waits there. A worker stays until the rounds are done
  /// that are allowed now.
  template <WaitPolicy Wait>
  static void enter(const JobCall& call) noexcept BDSM_NONBLOCKING {
    if (call.ctx == nullptr || call.kind != JobKind::ahead) return;
    ListJob& j = *static_cast<ListJob*>(call.ctx);
    if (call.participant == 0) {
      j.caller_ = call;
      return;
    }
    Participant<Wait> me(j, call, true);
    me.come();
    const std::uint64_t last = j.allowed();
    me.work([&j, last]() noexcept { return j.is_done(last); });
  }
  /// What the caller takes part for.
  enum class Until : std::uint8_t {
    begun,   ///< that the round which it has just allowed begins
    result,  ///< a round's result
    joined,  ///< the workers whom it has called, or a round's end; it may be sent away
    done,    ///< a round's end
  };
  /// The caller's part, under the bound executor's policy, until that is so (of round r).
  template <WaitPolicy Wait>
  static void caller_part(ListJob& j, Until until, std::uint64_t r) noexcept BDSM_NONBLOCKING {
    Participant<Wait> me(j, j.caller_, until == Until::joined);
    switch (until) {
      case Until::begun:
        return me.begin();
      case Until::result:
        return me.work([&j, r]() noexcept { return j.has_result(r); });
      case Until::joined:
        return me.work([&j, r]() noexcept { return j.all_have_come() || j.is_done(r); });
      case Until::done:
        return me.work([&j, r]() noexcept { return j.is_done(r); });
    }
  }

  // The plan and the binding: written at plan time, then only read, by every thread.
  ListSpec spec_;                 ///< the work
  Executor* executor_ = nullptr;  ///< whose workers help; null: nobody's
  JobFn enter_ = nullptr;         ///< the job function under its policy
  /// The caller's part under it.
  void (*caller_part_)(ListJob&, Until,
                       std::uint64_t) noexcept BDSM_NONBLOCKING = &ListJob::caller_part<SpinWait>;
  bool ready_ = false;            ///< init() has succeeded
  std::uint64_t fp_control_ = 0;  ///< the caller's in allow(); it changes only while no round is under way

  // The words that the threads share (the overview's table), and what goes with them.
  Units open_[kRows];  ///< the open list of each row
  Units left_[kRows];  ///< its units that nobody has reported yet
  RowsLeft rows_;      ///< how many rows of the round are not over
  Rounds allowed_;     ///< how many rounds may be done
  Token rest_;         ///< who begins the next round, when the job rests
  Rounds done_;        ///< how many are done to their end
  Rounds result_;      ///< the last one whose result is there
  Rounds came_;        ///< how many times a worker has come
  Progress progress_;  ///< what parked waiters sleep on

  // The caller's own, on a granule that no worker reads, because it changes with every allow().
  alignas(kSharingGranule) JobCall caller_;  ///< what the executor handed participant 0, for its waits
  std::uint64_t called_ = 0;                 ///< where `came` stands when all have come whom it has called
};

}  // namespace bdsm::rt
#endif  // !BDSM_EMBEDDED
