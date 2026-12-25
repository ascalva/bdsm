#pragma once
// -- Tests / Workgroup fakes: a pretend libdispatch that notes every rule a caller breaks -------------------
// OBJECT:    what test_workgroups.cpp puts in place of the system's workgroup calls: FakeDispatch, a world of
//            pretend workgroups with their references, members and started intervals, and the traits that
//            reach it (FakeIntervalTraits, FakeGroupTraits); FakeThread, who the calling thread is to it (a
//            worker, the audio thread, inside a region or not), with ActAs to play several on one thread;
//            CallLog and the Logged traits, which record each call around the fakes or the system's own;
//            MovedCounter, a duration counter a test can move; and WorkerMarks, the pool's observer that
//            tells each worker who it is.
// INVARIANT: the fakes refuse and accept as libdispatch does (work_interval.hpp's table, measured on macOS
//            27), and where the system would end the process, or a rule of the pools' own is broken, they
//            count it against that rule (Rule) and go on; a pretend workgroup's memory lasts as long as its
//            world, so a call on a released one is a count too, never a crash; every call a real-time thread
//            may make (BDSM_NONBLOCKING) is made of atomics and thread-locals alone: no lock, no allocation
//            once the thread is marked.
// ENFORCED:  test: test_workgroups.cpp's "the fakes keep libdispatch's rules" (each rule broken once on
//            purpose, and counted once), and the mutants W11, W12, W15 and W16, which show as broken rules or
//            failed starts (scripts/mutants); review: the agreement with the system, beside
//            test_workgroups.cpp's "private interval: what the system allows", which asks the system the same
//            questions.
// SEE:       pools/workgroups/include/bdsm/pools/{work_interval.hpp, workgroup_ring.hpp, membership.hpp} (the
//            code under test, and the concepts these traits meet); block_pool_fixture.hpp (the pools' other
//            seams); the P6 plan's P6.3 (artifacts/m3/p6/P6-plan.md, gitignored).
//
// Why a pretend libdispatch. Most mistakes with workgroups end the process, inside a host the host's: a start
// from a thread that is not a member, a leave with the wrong token, a started interval released. A test
// cannot make them and look at the result. And some would pass unseen: a worker that leaves a workgroup the
// ring has already let go gets away with it, because the system holds a reference of its own for each
// member; it only frees the object, on a real-time thread. So the code takes its system calls through traits,
// and here they lead to a world that knows the rules, keeps the books and writes down every breach.
//
// The books. A FakeGroup counts references by owner: ours, taken by the code under test (an interval's
// create, a ring slot's copy), and the host's, the test's own. It counts members, and knows whether its
// interval is started or it was cancelled. The rules that the system enforces by ending the process are
// checked on all of them together; the pools' own (never a join or a leave on a workgroup we no longer
// hold; never a release on a real-time thread, the audio thread's or a worker's, or while a worker is in it;
// no workgroup call inside a region) on ours.
//
// Who is calling. Membership of a workgroup belongs to a thread, so the fakes ask the calling thread who it
// is: its FakeThread, found through a thread_local pointer that the pool's observer sets as a worker starts
// (WorkerMarks), or the test for the thread that plays the audio thread (mark_audio_thread). A thread nobody
// marked is nobody: it may prepare, release and reclaim, not join. A test that steps the ring's handshake one
// move at a time plays all parts from one thread instead: ActAs makes the calls in its scope come from
// another FakeThread.
//
// Not here: the cases (test_workgroups.cpp); what the calls mean (the headers under test).

#include <algorithm>
#include <array>
#include <atomic>
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <mach/mach_time.h>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "bdsm/config.hpp"
#include "bdsm/pools/block_pool.hpp"
#include "bdsm/pools/escape.hpp"
#include "bdsm/pools/timed_spin.hpp"
#include "bdsm/pools/work_interval.hpp"
#include "bdsm/pools/workgroup_ring.hpp"

namespace bdsmtest::workgroups {

class FakeDispatch;

// ===========================================================================================================
// The rules, and who is calling
// ===========================================================================================================

/// The rules a call can break. The first seven end the process on macOS; the others are the pools' own.
enum class Rule : std::uint8_t {
  start_by_outsider,       ///< an interval started by a thread that is not a member
  finish_by_outsider,      ///< and finished by one
  leave_without_join,      ///< a leave with no join behind it: another thread's token, group, or none
  exit_as_member,          ///< a thread exited while a member
  released_while_started,  ///< the last reference dropped with the interval started
  released_twice,          ///< a reference dropped that nobody held
  used_after_free,         ///< any call on a workgroup with no reference left at all
  join_after_release,      ///< a join of a workgroup we no longer hold a reference to
  leave_after_release,     ///< a leave of one (the member's exit then frees it on its thread)
  released_while_joined,   ///< our reference dropped while a worker is a member
  released_in_real_time,   ///< a reference of ours dropped on the audio thread or a worker
  called_in_region,        ///< a workgroup call inside a worker's region
  count_,                  ///< how many there are
};
inline constexpr std::size_t kRules = static_cast<std::size_t>(Rule::count_);

/// A rule's name, for reports.
[[nodiscard]] inline const char* rule_name(Rule r) {
  constexpr std::array<const char*, kRules> names{
      "a start by an outsider",          "a finish by an outsider",
      "a leave without a join",          "a thread's exit as a member",
      "a release while started",         "a release nobody held",
      "a call on a freed workgroup",     "a join after our release",
      "a leave after our release",       "a release while a worker is in it",
      "a release on a real-time thread", "a workgroup call in a region"};
  return names[static_cast<std::size_t>(r)];
}

/// A pretend workgroup (the overview's books). Owned by its FakeDispatch for that world's lifetime.
struct FakeGroup {
  int id = 0;                          ///< its number in its world, from 1
  std::atomic<int> ours{0};            ///< references the code under test holds
  std::atomic<int> host{0};            ///< references the test holds, as the host
  std::atomic<int> members{0};         ///< threads in it
  std::atomic<bool> started{false};    ///< its interval is started
  std::atomic<bool> cancelled{false};  ///< it was cancelled (cancel())
};

/// Who a thread is to the fakes (the overview): one per thread, or one per part a test plays (ActAs).
struct FakeThread {
  int worker = 0;                 ///< its participant index; 0: not a worker
  bool audio = false;             ///< it plays the audio thread
  bool in_region = false;         ///< a worker between its region's opening and its close
  FakeGroup* in = nullptr;        ///< the workgroup it is a member of
  FakeDispatch* world = nullptr;  ///< that workgroup's world (for the check at its exit)
  std::uint64_t rng = 1;          ///< its random numbers (the odds of a failure): never 0

  FakeThread() = default;
  /// The thread's exit (or the part's end): a member then breaks a rule.
  ~FakeThread();
  FakeThread(const FakeThread&) = delete;
  FakeThread& operator=(const FakeThread&) = delete;
};

namespace detail {
/// The calling thread's part; null: nobody has marked it. A plain pointer, so that reading it registers no
/// destructor, which would allocate.
inline thread_local FakeThread* t_part = nullptr;
/// The part of every thread nobody marked: read, never written.
inline FakeThread nobody{};
}  // namespace detail

/// The calling thread becomes part of the fakes' world, as a part of its own that ends with the thread. An
/// ordinary call (its first registers the part's destructor): before the thread's first nonblocking one.
inline FakeThread& mark_thread() noexcept {
  thread_local FakeThread own;
  detail::t_part = &own;
  return own;
}

BDSM_POOLS_ESCAPE_BEGIN
/// The calling thread's part. A test's escape: it reads a thread-local, which a nonblocking function may not
/// (macOS allocates a thread's thread-locals at its first read of one).
[[nodiscard]] inline FakeThread& self() noexcept BDSM_NONBLOCKING {
  [[maybe_unused]] const bdsm::pools::RealtimeOff off{};
  return detail::t_part != nullptr ? *detail::t_part : detail::nobody;
}
BDSM_POOLS_ESCAPE_END

/// The calls made in its scope, on this thread, come from `who`.
class ActAs {
 public:
  explicit ActAs(FakeThread& who) noexcept : before_(detail::t_part) { detail::t_part = &who; }
  ~ActAs() { detail::t_part = before_; }
  ActAs(const ActAs&) = delete;
  ActAs& operator=(const ActAs&) = delete;

 private:
  FakeThread* before_;  ///< the part before it
};

/// The calling thread is the audio thread from here on.
inline void mark_audio_thread() noexcept { mark_thread().audio = true; }

// ===========================================================================================================
// FakeDispatch: the pretend libdispatch
// ===========================================================================================================

/// The odds that a call fails, in thousandths, for the random runs.
struct Odds {
  int join = 0;    ///< a join, with EINVAL
  int start = 0;   ///< a start, with EBUSY or EINVAL
  int finish = 0;  ///< a finish, with EBUSY or EINVAL: the interval stays started
};

/// The world of pretend workgroups (the overview). The test's, declared before whatever uses it. create(),
/// host_create(), held_by_us() and members() take a lock and breaches() builds a string: not on a real-time
/// thread, whose calls are the ones marked BDSM_NONBLOCKING.
class FakeDispatch {
 public:
  FakeDispatch() = default;
  FakeDispatch(const FakeDispatch&) = delete;
  FakeDispatch& operator=(const FakeDispatch&) = delete;

  // -- The test's side: the host, the faults, the clock -----------------------------------------------------

  /// A new workgroup of the host's, with the host's one reference.
  FakeGroup* host_create() {
    FakeGroup* g = make();
    g->host.store(1, std::memory_order_relaxed);
    return g;
  }
  /// The host drops its reference to `g`, as it may at any moment.
  void host_release(FakeGroup* g) noexcept { g->host.fetch_sub(1, std::memory_order_relaxed); }
  /// The host cancels `g`: joins and starts fail from now on.
  static void cancel(FakeGroup* g) noexcept { g->cancelled.store(true, std::memory_order_relaxed); }

  /// Worker w's joins fail with `error` from now on (0: they work).
  void fail_joins(int w, int error) noexcept {
    join_error_[static_cast<std::size_t>(w)].store(error, std::memory_order_relaxed);
  }
  /// The next `n` starts fail with `error`, before anything is started.
  void fail_starts(int n, int error) noexcept {
    start_error_.store(error, std::memory_order_relaxed);
    failing_starts_.store(n, std::memory_order_relaxed);
  }
  /// The next `n` finishes fail with `error`: the interval stays started.
  void fail_finishes(int n, int error) noexcept {
    finish_error_.store(error, std::memory_order_relaxed);
    failing_finishes_.store(n, std::memory_order_relaxed);
  }
  /// Random failures from now on, at `odds` (none by default).
  void set_odds(const Odds& odds) noexcept {
    odds_join_.store(odds.join, std::memory_order_relaxed);
    odds_start_.store(odds.start, std::memory_order_relaxed);
    odds_finish_.store(odds.finish, std::memory_order_relaxed);
  }
  /// Its mach_absolute_time runs `ticks` ahead of the duration counter (behind it, if negative).
  void set_clock_offset(std::int64_t ticks) noexcept {
    clock_offset_.store(ticks, std::memory_order_relaxed);
  }
  /// Its mach_absolute_time now, as the host's audio thread reads it to stamp a block.
  [[nodiscard]] std::uint64_t now() const noexcept BDSM_NONBLOCKING {
    return bdsm::pools::counter_now() +
           static_cast<std::uint64_t>(clock_offset_.load(std::memory_order_relaxed));
  }

  /// Times rule `r` was broken.
  [[nodiscard]] long broken(Rule r) const noexcept {
    return broken_[static_cast<std::size_t>(r)].load(std::memory_order_relaxed);
  }
  /// Every breach, "3 x a leave without a join; ..."; empty if there is none.
  [[nodiscard]] std::string breaches() const {
    std::string s;
    for (std::size_t r = 0; r < kRules; ++r) {
      const long n = broken(static_cast<Rule>(r));
      if (n == 0) continue;
      s += (s.empty() ? "" : "; ") + std::to_string(n) + " x " + rule_name(static_cast<Rule>(r));
    }
    return s;
  }
  /// References the code under test still holds, over every workgroup.
  [[nodiscard]] int held_by_us() {
    const std::lock_guard<std::mutex> lock(making_);
    int n = 0;
    for (const FakeGroup& g : groups_) n += g.ours.load(std::memory_order_relaxed);
    return n;
  }
  /// Threads still members, over every workgroup.
  [[nodiscard]] int members() {
    const std::lock_guard<std::mutex> lock(making_);
    int n = 0;
    for (const FakeGroup& g : groups_) n += g.members.load(std::memory_order_relaxed);
    return n;
  }

  // -- libdispatch's side: what the traits call -------------------------------------------------------------

  /// A new interval of ours (AudioWorkIntervalCreate).
  FakeGroup* create() {
    FakeGroup* g = make();
    g->ours.store(1, std::memory_order_relaxed);
    return g;
  }
  /// One more reference of ours (os_retain).
  void retain(FakeGroup* g) noexcept BDSM_NONBLOCKING {
    if (!alive(g)) breach(Rule::used_after_free);
    g->ours.fetch_add(1, std::memory_order_relaxed);
  }
  /// One reference of ours dropped (os_release).
  void release(FakeGroup* g) noexcept BDSM_NONBLOCKING {
    if (self().audio || self().worker != 0) breach(Rule::released_in_real_time);
    if (g->ours.fetch_sub(1, std::memory_order_acq_rel) <= 0) breach(Rule::released_twice);
    if (g->members.load(std::memory_order_relaxed) > 0 && g->ours.load(std::memory_order_relaxed) <= 0)
      breach(Rule::released_while_joined);
    if (!alive(g) && g->started.load(std::memory_order_relaxed)) breach(Rule::released_while_started);
  }
  /// The calling thread joins `g` (os_workgroup_join).
  [[nodiscard]] int join(FakeGroup* g, FakeThread*& token) noexcept BDSM_NONBLOCKING {
    FakeThread& me = self();
    if (&me == &detail::nobody) return EPERM;  // a thread the test forgot to mark
    if (me.in_region) breach(Rule::called_in_region);
    if (g == nullptr) {  // a slot emptied under it: the system would crash
      breach(Rule::join_after_release);
      return EINVAL;
    }
    if (!alive(g)) {
      breach(Rule::used_after_free);
      return EINVAL;
    }
    if (g->ours.load(std::memory_order_relaxed) <= 0) breach(Rule::join_after_release);
    if (me.in != nullptr) return EALREADY;
    if (g->cancelled.load(std::memory_order_relaxed)) return EINVAL;
    const int w = std::clamp(me.worker, 0, kWorkers - 1);
    const int error = join_error_[static_cast<std::size_t>(w)].load(std::memory_order_relaxed);
    if (error != 0) return error;
    if (odd(me, odds_join_)) return EINVAL;
    me.in = g;
    me.world = this;
    g->members.fetch_add(1, std::memory_order_relaxed);
    token = &me;
    return 0;
  }
  /// The calling thread, a member of `g` by `token`, leaves it (os_workgroup_leave).
  void leave(FakeGroup* g, FakeThread*& token) noexcept BDSM_NONBLOCKING {
    FakeThread& me = self();
    if (me.in_region) breach(Rule::called_in_region);
    if (g == nullptr && me.in != nullptr) {  // its slot emptied under it: the system would crash
      breach(Rule::leave_after_release);
      g = me.in;
    }
    if (token != &me || me.in != g) {
      breach(Rule::leave_without_join);
      return;
    }
    if (g->ours.load(std::memory_order_relaxed) <= 0) breach(Rule::leave_after_release);
    me.in = nullptr;
    token = nullptr;
    g->members.fetch_sub(1, std::memory_order_relaxed);
  }
  /// The calling thread starts `g`'s interval (os_workgroup_interval_start).
  [[nodiscard]] int start(FakeGroup* g, std::uint64_t start_abs,
                          std::uint64_t deadline_abs) noexcept BDSM_NONBLOCKING {
    FakeThread& me = self();
    if (me.in_region) breach(Rule::called_in_region);
    if (!alive(g)) breach(Rule::used_after_free);
    if (me.in != g) {
      breach(Rule::start_by_outsider);
      return EINVAL;
    }
    if (deadline_abs < start_abs || start_abs > now()) return EINVAL;
    if (take(failing_starts_)) return start_error_.load(std::memory_order_relaxed);
    if (odd(me, odds_start_)) return refusal(me);
    if (g->cancelled.load(std::memory_order_relaxed)) return EINVAL;
    return g->started.exchange(true, std::memory_order_relaxed) ? EINVAL : 0;
  }
  /// The calling thread finishes it (os_workgroup_interval_finish).
  [[nodiscard]] int finish(FakeGroup* g) noexcept BDSM_NONBLOCKING {
    FakeThread& me = self();
    if (me.in_region) breach(Rule::called_in_region);
    if (!alive(g)) breach(Rule::used_after_free);
    if (me.in != g) {
      breach(Rule::finish_by_outsider);
      return EINVAL;
    }
    if (take(failing_finishes_)) return finish_error_.load(std::memory_order_relaxed);
    if (odd(me, odds_finish_)) return refusal(me);
    return g->started.exchange(false, std::memory_order_relaxed) ? 0 : EINVAL;
  }

  /// Rule `r` was broken once more.
  void breach(Rule r) noexcept BDSM_NONBLOCKING {
    broken_[static_cast<std::size_t>(r)].fetch_add(1, std::memory_order_relaxed);
  }

 private:
  static constexpr int kWorkers = 64;  ///< the workers whose joins can be made to fail

  /// A new workgroup in the books, with no reference yet.
  FakeGroup* make() {
    const std::lock_guard<std::mutex> lock(making_);
    FakeGroup& g = groups_.emplace_back();
    g.id = static_cast<int>(groups_.size());
    return &g;
  }
  /// Someone still holds a reference to `g` (a member holds the system's own).
  [[nodiscard]] static bool alive(const FakeGroup* g) noexcept BDSM_NONBLOCKING {
    return g->ours.load(std::memory_order_relaxed) + g->host.load(std::memory_order_relaxed) +
               g->members.load(std::memory_order_relaxed) >
           0;
  }
  /// One of a set number of failures, if any is left.
  [[nodiscard]] static bool take(std::atomic<int>& left) noexcept BDSM_NONBLOCKING {
    const int n = left.load(std::memory_order_relaxed);
    if (n <= 0) return false;
    left.store(n - 1, std::memory_order_relaxed);
    return true;
  }
  /// True `odds` times in a thousand, by the caller's own random numbers (xorshift64).
  [[nodiscard]] static bool odd(FakeThread& me, const std::atomic<int>& odds) noexcept BDSM_NONBLOCKING {
    const int per_mille = odds.load(std::memory_order_relaxed);
    if (per_mille <= 0) return false;
    me.rng ^= me.rng << 13U;
    me.rng ^= me.rng >> 7U;
    me.rng ^= me.rng << 17U;
    return static_cast<int>(me.rng % 1000U) < per_mille;
  }

  /// The error of a start or a finish made to fail at random: as the kernel's, not only EBUSY.
  [[nodiscard]] static int refusal(const FakeThread& me) noexcept BDSM_NONBLOCKING {
    return ((me.rng >> 32U) & 1U) != 0 ? EBUSY : EINVAL;
  }

  std::mutex making_;                                    ///< the books' growth
  std::deque<FakeGroup> groups_;                         ///< every workgroup made, freed or not
  std::array<std::atomic<long>, kRules> broken_{};       ///< breaches, by rule
  std::array<std::atomic<int>, kWorkers> join_error_{};  ///< worker w's joins fail with this; 0: they work
  std::atomic<int> failing_starts_{0};                   ///< starts still to fail
  std::atomic<int> start_error_{0};                      ///< with this error
  std::atomic<int> failing_finishes_{0};                 ///< finishes still to fail
  std::atomic<int> finish_error_{0};                     ///< with this error
  std::atomic<int> odds_join_{0};                        ///< Odds::join
  std::atomic<int> odds_start_{0};                       ///< Odds::start
  std::atomic<int> odds_finish_{0};                      ///< Odds::finish
  std::atomic<std::int64_t> clock_offset_{0};            ///< its clock less the counter, ticks
};

inline FakeThread::~FakeThread() {
  if (in != nullptr && world != nullptr) world->breach(Rule::exit_as_member);
}

// ===========================================================================================================
// The traits that lead to a FakeDispatch
// ===========================================================================================================

/// PrivateInterval's traits on a FakeDispatch.
struct FakeIntervalTraits {
  using Handle = FakeGroup*;      ///< a pretend interval; null: none
  using Token = FakeThread*;      ///< the thread that joined; null: none
  FakeDispatch* world = nullptr;  ///< the world it leads to

  [[nodiscard]] Handle create(const char* /*name*/) noexcept { return world->create(); }
  [[nodiscard]] static int max_parallel_threads(Handle /*g*/) noexcept { return 4; }
  [[nodiscard]] int join(Handle g, Token& t) noexcept BDSM_NONBLOCKING { return world->join(g, t); }
  void leave(Handle g, Token& t) noexcept BDSM_NONBLOCKING { world->leave(g, t); }
  [[nodiscard]] int start(Handle g, std::uint64_t at, std::uint64_t due) noexcept BDSM_NONBLOCKING {
    return world->start(g, at, due);
  }
  [[nodiscard]] int finish(Handle g) noexcept BDSM_NONBLOCKING { return world->finish(g); }
  void release(Handle g) noexcept { world->release(g); }
};
static_assert(bdsm::pools::IntervalTraits<FakeIntervalTraits>);

/// WorkgroupRing's traits on a FakeDispatch.
struct FakeGroupTraits {
  using Group = FakeGroup*;       ///< what the host delivers; null: no workgroup
  using Stored = FakeGroup*;      ///< a slot's copy; null: an empty slot
  using Token = FakeThread*;      ///< the thread that joined; null: none
  FakeDispatch* world = nullptr;  ///< the world it leads to

  [[nodiscard]] static bool null(Group g) noexcept BDSM_NONBLOCKING { return g == nullptr; }
  [[nodiscard]] static bool same(Stored s, Group g) noexcept BDSM_NONBLOCKING { return s == g; }
  void store(Stored& slot, Group g) noexcept BDSM_NONBLOCKING {
    world->retain(g);
    slot = g;
  }
  void clear(Stored& slot) noexcept {
    if (slot != nullptr) world->release(slot);
    slot = nullptr;
  }
  [[nodiscard]] int join(Stored g, Token& t) noexcept BDSM_NONBLOCKING { return world->join(g, t); }
  void leave(Stored g, Token& t) noexcept BDSM_NONBLOCKING { world->leave(g, t); }
};
static_assert(bdsm::pools::GroupTraits<FakeGroupTraits>);

// ===========================================================================================================
// The log of the calls made, around the fakes or the system's own
// ===========================================================================================================

/// What a call was.
enum class What : std::uint8_t {
  create,   ///< an interval made
  join,     ///< a thread joined, or failed to
  leave,    ///< it left
  start,    ///< an interval started, or failed to
  finish,   ///< and finished
  release,  ///< our reference to an interval dropped
};

/// One call, as the log keeps it.
struct Call {
  What what = What::create;        ///< the call
  int worker = 0;                  ///< the calling worker; 0: another thread
  bool in_region = false;          ///< it was inside its region
  int error = 0;                   ///< what the call returned; 0 for those that return nothing
  std::uint64_t start_abs = 0;     ///< a start's first argument
  std::uint64_t deadline_abs = 0;  ///< its second
  std::uint64_t now = 0;           ///< mach_absolute_time (or the world's) just before a start
};

/// The calls made, in the order they were noted. Written from any thread, one slot each (nonblocking, no
/// lock); read once the threads that write it have stopped or rest (parked: that alone orders nothing, so
/// each write is released in `kept_`, which calls() acquires). Calls beyond its capacity are counted, not
/// kept.
class CallLog {
 public:
  /// Room for `capacity` calls.
  explicit CallLog(std::size_t capacity) : calls_(std::make_unique<Call[]>(capacity)), capacity_(capacity) {}
  /// One more call.
  void add(const Call& c) noexcept BDSM_NONBLOCKING {
    const std::size_t i = made_.fetch_add(1, std::memory_order_relaxed);
    if (i < capacity_) calls_.get()[i] = c;
    kept_.fetch_add(1, std::memory_order_release);
  }
  /// The calls kept, in order.
  [[nodiscard]] std::vector<Call> calls() const {
    (void)kept_.load(std::memory_order_acquire);
    return {calls_.get(), calls_.get() + std::min(made_.load(std::memory_order_relaxed), capacity_)};
  }
  /// Every call was kept.
  [[nodiscard]] bool complete() const noexcept { return made_.load(std::memory_order_relaxed) <= capacity_; }
  /// Back to empty (no writer running).
  void clear() noexcept { made_.store(0, std::memory_order_relaxed); }

 private:
  std::unique_ptr<Call[]> calls_;     ///< the calls
  std::size_t capacity_;              ///< how many fit
  std::atomic<std::size_t> made_{0};  ///< calls made
  std::atomic<std::size_t> kept_{0};  ///< calls written: what orders calls() after them
};

BDSM_POOLS_ESCAPE_BEGIN
/// The clock a start is judged by: the world's, or the system's (mach_absolute_time carries no annotation,
/// and is no system call).
[[nodiscard]] inline std::uint64_t interval_now(const FakeIntervalTraits& t) noexcept BDSM_NONBLOCKING {
  return t.world->now();
}
[[nodiscard]] inline std::uint64_t interval_now(const bdsm::pools::OsIntervalTraits& /*t*/) noexcept
    BDSM_NONBLOCKING {
  return mach_absolute_time();
}
BDSM_POOLS_ESCAPE_END

/// PrivateInterval's traits `Base`, each call noted in `log` as well (null: none is).
template <bdsm::pools::IntervalTraits Base>
struct LoggedIntervalTraits {
  using Handle = typename Base::Handle;  ///< Base's
  using Token = typename Base::Token;    ///< Base's
  Base base{};                           ///< the calls themselves
  CallLog* log = nullptr;                ///< where they are noted

  [[nodiscard]] Handle create(const char* name) noexcept {
    const Handle h = base.create(name);
    note(What::create, h == Handle{} ? ENOMEM : 0);
    return h;
  }
  [[nodiscard]] int max_parallel_threads(Handle h) noexcept { return base.max_parallel_threads(h); }
  [[nodiscard]] int join(Handle h, Token& t) noexcept BDSM_NONBLOCKING {
    return note(What::join, base.join(h, t));
  }
  void leave(Handle h, Token& t) noexcept BDSM_NONBLOCKING {
    base.leave(h, t);
    note(What::leave, 0);
  }
  [[nodiscard]] int start(Handle h, std::uint64_t at, std::uint64_t due) noexcept BDSM_NONBLOCKING {
    const std::uint64_t now = interval_now(base);
    return note(What::start, base.start(h, at, due), at, due, now);
  }
  [[nodiscard]] int finish(Handle h) noexcept BDSM_NONBLOCKING { return note(What::finish, base.finish(h)); }
  void release(Handle h) noexcept {
    base.release(h);
    note(What::release, 0);
  }

 private:
  /// The call noted; returns its error.
  int note(What what, int error, std::uint64_t at = 0, std::uint64_t due = 0,
           std::uint64_t now = 0) noexcept BDSM_NONBLOCKING {
    if (log != nullptr) {
      const FakeThread& me = self();
      log->add(Call{what, me.worker, me.in_region, error, at, due, now});
    }
    return error;
  }
};

/// WorkgroupRing's traits `Base`, each join and leave noted in `log` as well (null: none is).
template <bdsm::pools::GroupTraits Base>
struct LoggedGroupTraits {
  using Group = typename Base::Group;    ///< Base's
  using Stored = typename Base::Stored;  ///< Base's
  using Token = typename Base::Token;    ///< Base's
  Base base{};                           ///< the calls themselves
  CallLog* log = nullptr;                ///< where they are noted

  [[nodiscard]] bool null(const Group& g) noexcept BDSM_NONBLOCKING { return base.null(g); }
  [[nodiscard]] bool same(const Stored& s, const Group& g) noexcept BDSM_NONBLOCKING {
    return base.same(s, g);
  }
  void store(Stored& slot, const Group& g) noexcept BDSM_NONBLOCKING { base.store(slot, g); }
  void clear(Stored& slot) noexcept { base.clear(slot); }
  [[nodiscard]] int join(const Stored& g, Token& t) noexcept BDSM_NONBLOCKING {
    const int error = base.join(g, t);
    note(What::join, error);
    return error;
  }
  void leave(const Stored& g, Token& t) noexcept BDSM_NONBLOCKING {
    base.leave(g, t);
    note(What::leave, 0);
  }

 private:
  /// The call noted.
  void note(What what, int error) noexcept BDSM_NONBLOCKING {
    if (log == nullptr) return;
    const FakeThread& me = self();
    log->add(Call{what, me.worker, me.in_region, error, 0, 0, 0});
  }
};

// ===========================================================================================================
// The ring's clock, moved; and the observer that tells each worker who it is
// ===========================================================================================================

/// The duration counter, moved ahead by the test: a second passes for the ring's rate rule without waiting.
struct MovedCounter {
  static inline std::atomic<std::uint64_t> ahead{0};  ///< ticks added
  /// The counter now, moved.
  [[nodiscard]] static std::uint64_t now() noexcept BDSM_NONBLOCKING {
    return bdsm::pools::counter_now() + ahead.load(std::memory_order_relaxed);
  }
  /// `seconds` pass.
  static void pass(double seconds) {
    ahead.fetch_add(static_cast<std::uint64_t>(seconds * bdsm::pools::counter_info().hz),
                    std::memory_order_relaxed);
  }
};

/// The pool's observer in these tests: tells each worker's FakeThread its index and its random numbers' seed
/// at its start, and marks its regions; then passes every call on to `inner`, if there is one. The test's,
/// declared before the pool.
class WorkerMarks final : public bdsm::pools::PoolObserver {
 public:
  explicit WorkerMarks(std::uint64_t seed = 1, bdsm::pools::PoolObserver* inner = nullptr) noexcept
      : seed_(seed), inner_(inner) {}

  void attach(int w) noexcept override {
    FakeThread& me = mark_thread();
    me.worker = w;
    me.rng = (seed_ * 0x9E3779B97F4A7C15U) ^ (static_cast<std::uint64_t>(w) * 0xBF58476D1CE4E5B9U);
    me.rng |= 1U;
    if (inner_ != nullptr) inner_->attach(w);
  }
  void region_open(int w, const bdsm::pools::BlockInfo& b) noexcept BDSM_NONBLOCKING override {
    self().in_region = true;
    if (inner_ != nullptr) inner_->region_open(w, b);
  }
  void region_close(int w, const bdsm::pools::BlockInfo& b) noexcept BDSM_NONBLOCKING override {
    if (inner_ != nullptr) inner_->region_close(w, b);
    self().in_region = false;
  }
  void note_park(int w, std::uint64_t id) noexcept BDSM_NONBLOCKING override {
    if (inner_ != nullptr) inner_->note_park(w, id);
  }
  void note_wake(std::uint64_t id) noexcept BDSM_NONBLOCKING override {
    if (inner_ != nullptr) inner_->note_wake(id);
  }

 private:
  std::uint64_t seed_;                ///< the run's seed
  bdsm::pools::PoolObserver* inner_;  ///< the observer behind it; null: none
};

}  // namespace bdsmtest::workgroups
