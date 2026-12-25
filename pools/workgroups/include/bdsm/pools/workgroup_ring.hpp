#pragma once
// -- Pools / Workgroup ring: the host's workgroups, handed from the audio thread to the workers -------------
// OBJECT:    WorkgroupRing<Traits, Counter>: kSlots slots, each able to hold one workgroup the host has
//            delivered, and the ring's word, which says what the workers should be in now: a slot's
//            workgroup, or the pool's private interval, while none is delivered and once the ring has given
//            up. push() on the audio thread, sync_self() on each worker, reclaim() on the message thread.
//            OsGroupTraits, libdispatch's calls behind it; the concept GroupTraits, which they, the plugin's
//            JUCE traits (the P6 plan's P6.5) and the tests' fakes meet; RingCounts, what it reports.
// INVARIANT: the audio thread keeps a reference (a retain, no heap once reopen() has run) and never drops
//            one, so it never frees a workgroup; a slot is released on the message thread only, once another
//            has taken its place and no worker is in it or between reading the ring and joining; so a worker
//            never joins or leaves a workgroup whose reference the ring has dropped, and its leave never
//            frees one; a slot nobody joined never waits for a parked worker; a worker leaves with its own
//            token, on its own thread; the current workgroup delivered again changes nothing; with no free
//            slot, or more than kMaxChanges changes in a second, the ring gives up until reopen(): the
//            workers are asked back into the private interval, and what is delivered meanwhile is dropped.
// ENFORCED:  test: test_workgroups.cpp's "workgroup ring: ..." and "membership: ..." cases, on fake traits
//            that record every call with its thread (no release on the audio thread or a worker; no join or
//            leave of a released workgroup; slots that parked workers never joined reclaimed; the ring full,
//            and hurried) and on real workgroups with workers running jobs while the "device" changes, with
//            the ring's reference the last one among them; the first reference's calls of the heap counted,
//            with and without a prepare; its stress case under ThreadSanitizer, on a Mac
//            (scripts/ci_local.sh tsan: CI's ThreadSanitizer job is Linux's, which has no workgroups); the
//            mutants W12 (a slot reclaimed while a worker is in it) and W15 (the audio thread releasing the
//            workgroup it replaces), checked patches of this file (scripts/mutants) that those cases must
//            fail, W15 under RealtimeSanitizer too, which reports the free; static: push, target, changed,
//            sync_self, join_self and leave_self are BDSM_NONBLOCKING, compiled from a nonblocking function
//            (pools/workgroups/header_check.cpp), and the word's encoding is checked below; review: the
//            handshake's order (the overview; ThreadSanitizer checks the races, not the argument).
// SEE:       ADR-0003 5.6 (macOS, AU and Standalone: the ring), 5.2's P6 note, its item (d) (retired
//            workgroups released by the message thread only) and its line of 2026-12-22 on a ring that gives
//            up; membership.hpp (what a worker does with the ring's answer); work_interval.hpp (the private
//            interval, and what ends the process); block_pool.hpp (quiesce(), the same handshake on jobs);
//            escape.hpp (the marks on the retain).
//
// Where the host's workgroups come from. A host that renders an Audio Unit in a workgroup tells it so: the
// system calls the unit's render context observer on the render thread, just before the first render in
// each new context, and JUCE turns that into audioWorkgroupContextChanged on the audio thread. The
// standalone app gets the same call when its audio device, and so the device's workgroup, changes. The
// workers must then leave the workgroup they are in and join the new one, each on its own thread, since a
// join and a leave act on the calling thread. The ring carries the news from the one thread to the others.
//
// Why the audio thread may not release. The host's reference may go at any moment (a device unplugged), so
// the ring keeps one of its own, taken on the audio thread: a retain, one atomic increment. Dropping it is
// another matter: the last reference dropped frees the object, and the audio thread must never free. A
// worker is a real-time thread too, and its leave would free the object if the ring's reference had gone
// first. So the ring's reference outlives every worker's stay in the workgroup, and the message thread
// drops it (5.2's P6 note, item (d)).
//
//   thread           call              what it does
//   audio thread     push(group)       a new workgroup into the next free slot, or null: "none"; then the
//                                      word; then the slot it replaces marked retired
//   each worker      sync_self(w, f)   if the word has moved: announce, read it, let f leave the old
//                                      workgroup and join the new one, take the announcement back
//   message thread   reclaim()         releases each retired slot that no worker is in or may be joining
//   message thread   reopen()          at a prepare: a ring that gave up takes workgroups again; and the
//                                      first reference's work done here (below)
//
// A slot's life: free, live (the word names it), retired (another took its place), free again. The audio
// thread moves it along the first two arrows, the message thread along the last.
//
// The first reference. A retain is a message to an Objective-C object, and the first message that a class
// gets makes the runtime allocate the class's method cache, under a lock: one call of the heap, 0.5 us, on
// the audio thread if nobody sent one before. libdispatch has a class for each kind of workgroup. So at
// every prepare the message thread makes one of each, retains it and lets it go: reopen() calls the traits'
// warm().
//
// The word. One 64-bit atomic, (generation << 8) | code: the code says what the workers should be in (0 the
// private interval, 1 .. kSlots that slot), and the generation counts the changes, so that a worker which
// slept through several sees that something changed even if the code is the same. A worker compares it with
// the word it last followed at each wake: one load, when nothing changed.
//
// The handshake, as quiesce()'s for jobs (block_pool.hpp). A worker between reading the word and joining
// holds a slot's workgroup in no way the message thread could see, so it says so first:
//
//   a worker, in sync_self()                     the message thread, in reclaim()
//   1  syncing = true                            1  the slot is retired (acquire)
//   2  reads the word                            2  reads syncing: true, leave the slot for now
//   3  leaves, held = -1 (release); joins,       3  reads held (acquire): this slot, leave it for now
//      held = the slot (release)
//   4  syncing = false (release)                 4  releases it, and marks it free (release)
//
// The steps syncing = true, both accesses of the word, and the read of syncing are seq_cst, so all of them
// fall in one order. Suppose the worker read the word that named slot k, and the audio thread has since
// moved it and retired k. The worker's read comes before that move, its announcement before the read, and
// the message thread, which saw k retired after the move, reads syncing after it. So it sees the
// announcement, or a later value: and the worker takes its announcement back only after it has stored
// held = k. Either way slot k stays. A worker that reads the word later finds another code: k is not named
// again until it has been free. When the worker leaves k, every value it stores in held from then on, -1 or
// the next slot, comes after the leave (release), so a message thread that reads any of them (acquire)
// releases slot k after the leave.
//
// A worker that sleeps. Workers park through blocks that run on the caller alone, and the ring may change
// many times meanwhile. A slot they joined before they parked stays until they wake (each keeps at most one
// back); the slots that came and went while they slept, they never held, so those are released at once.
//
// When the ring gives up. Two hosts' habits could make it a burden: one that never lets the message thread
// run, so that no slot is released, and one that renders the same unit in turn from threads of different
// workgroups, so that every worker would leave and join at every block (PL13 in the P6 plan). With no free
// slot, or at a change that is more than the kMaxChanges-th within a second (counter ticks, a duration), the
// ring gives up: its word then says what it says after a null, so that the workers go back to the private
// interval, once, and stay there until the next prepare, whatever is delivered meanwhile (or in none, where
// that interval cannot be used: membership.hpp). The interval is the pool's own and needs nothing of the
// host's. In no workgroup at all the workers of a quiet machine ran on the efficiency cores in 7 runs of 10;
// in an interval driven in every block, in none (work_interval.hpp).
//
// How much is too much. With at most kMaxChanges changes a second and reclaim() called twice a second (P6.5's
// timer), kSlots slots are enough for the current workgroup, a second's changes, and one slot held back by
// each of seven sleeping workers, a full pool on eight performance cores; a larger pool holds back more only
// if more than seven of its workers fell asleep in as many workgroups. So a full ring means, nearly always, a
// message thread that has stopped.
//
// Across prepares. The system calls the observer only when the context changes, so a workgroup delivered
// before a re-prepare is not delivered again after it: the ring keeps it, and the new workers find it at
// their first wake. After it gave up, reopen() starts from "none delivered": which workgroup is the host's
// now is not known until the next change, and the private interval is a safe place to wait for it.
//
// The traits. In the plugin a workgroup is a juce::AudioWorkgroup, which keeps its own reference and hides
// the system's handle, and whose join does not say whether it worked (PL3); its traits are P6.5's.
// OsGroupTraits calls libdispatch directly, for tests, the benchmark and runners without JUCE.
//
// Not here: what a worker does between leaving and joining, and the driver of the private interval
// (membership.hpp); who calls push() and reclaim(), and how often (P6.5).

#include <AudioToolbox/AudioWorkInterval.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <os/workgroup.h>

#include "bdsm/config.hpp"
#include "bdsm/pools/escape.hpp"
#include "bdsm/pools/timed_spin.hpp"
#include "bdsm/rt/executor.hpp"
#include "bdsm/rt/job.hpp"

namespace bdsm::pools {

// ===========================================================================================================
// The calls behind the ring, and what stands in for them in tests
// ===========================================================================================================

/// What a WorkgroupRing asks of its traits. Group: what the host delivers, borrowed for the call. Stored: a
/// slot's copy, with a reference of its own; default-constructed, an empty slot's. Token: a worker's proof
/// of its join. null, same and store run on the audio thread, nonblocking (store fills an empty slot: a
/// reference taken, no heap, nothing dropped); clear on the message thread (drops the slot's reference, and
/// may free); join (0, or an errno; 0 too from traits that cannot tell) and leave on a worker, nonblocking.
template <class T>
concept GroupTraits = std::copy_constructible<T> && std::default_initializable<typename T::Stored> &&
                      std::default_initializable<typename T::Token> &&
                      requires(T& t, const typename T::Group& group, typename T::Stored& slot,
                               const typename T::Stored& stored, typename T::Token& token) {
                        { t.null(group) } noexcept -> std::same_as<bool>;
                        { t.same(stored, group) } noexcept -> std::same_as<bool>;
                        { t.store(slot, group) } noexcept;
                        { t.clear(slot) } noexcept;
                        { t.join(stored, token) } noexcept -> std::same_as<int>;
                        { t.leave(stored, token) } noexcept;
                      };

/// libdispatch's calls on an os_workgroup_t.
struct OsGroupTraits {
  using Group = os_workgroup_t;             ///< the caller's, borrowed; null: no workgroup
  using Stored = os_workgroup_t;            ///< a reference of the slot's own; null: an empty slot
  using Token = os_workgroup_join_token_s;  ///< 40 bytes, no heap

  /// No workgroup.
  [[nodiscard]] static bool null(Group g) noexcept BDSM_NONBLOCKING { return g == nullptr; }
  /// The slot holds this workgroup. Its reference keeps the address from being another's.
  [[nodiscard]] static bool same(Stored s, Group g) noexcept BDSM_NONBLOCKING { return s == g; }

  // Calls that do not block but carry no annotation, so that -Wfunction-effects needs the marks (their second
  // use in escape.hpp): the retain (ADR-0003 5.6: "a retain, no heap"), and the join and the leave,
  // documented as real-time safe (5.2's P6 note, item (e)). RealtimeSanitizer stays on in all three: it would
  // report a free or a lock.
  BDSM_POOLS_ESCAPE_BEGIN
  /// Into an empty slot: one more reference to `g`.
  static void store(Stored& slot, Group g) noexcept BDSM_NONBLOCKING {
    os_retain(g);
    slot = g;
  }
  /// The calling thread joins; `token` is its proof. 0, or an errno (work_interval.hpp's table).
  [[nodiscard]] static int join(Stored g, Token& token) noexcept BDSM_NONBLOCKING {
    return os_workgroup_join(g, &token);
  }
  /// The calling thread, a member by `token`, leaves. Anything else ends the process.
  static void leave(Stored g, Token& token) noexcept BDSM_NONBLOCKING { os_workgroup_leave(g, &token); }
  BDSM_POOLS_ESCAPE_END

  /// Drops the slot's reference (the last one frees the workgroup) and empties it. On the message thread.
  static void clear(Stored& slot) noexcept {
    if (slot != nullptr) os_release(slot);
    slot = nullptr;
  }

  /// At a prepare, on the message thread: a workgroup of each of libdispatch's kinds (an interval, a parallel
  /// one, one made from another) is made, retained and let go, so that store()'s retain finds the class's
  /// method cache made (the overview's first reference). At every prepare, since code that a program loads
  /// can empty the caches: a few microseconds, but for the process's first interval, which the private one
  /// would cost otherwise (work_interval.hpp).
  static void warm() noexcept {
    const os_workgroup_interval_t interval =
        AudioWorkIntervalCreate("bdsm warm", OS_CLOCK_MACH_ABSOLUTE_TIME, nullptr);
    const std::array<os_workgroup_t, 3> kinds{
        interval, os_workgroup_parallel_create("bdsm warm", nullptr),
        interval == nullptr ? nullptr : os_workgroup_create_with_workgroup("bdsm warm", interval)};
    for (const os_workgroup_t g : kinds) {
      if (g == nullptr) continue;
      os_retain(g);
      os_release(g);
      os_release(g);
    }
  }
};
static_assert(GroupTraits<OsGroupTraits>);

// ===========================================================================================================
// What the ring asks of the workers: its word
// ===========================================================================================================

/// What the workers should be in, as the ring's word says it.
enum class RingAsk : std::uint8_t {
  interval = 0,  ///< the pool's private interval: none delivered, null the last, or the ring gave up
  group = 1,     ///< a slot's workgroup
};

/// The ring's word, decoded.
struct RingTarget {
  RingAsk ask = RingAsk::interval;  ///< what the workers should be in
  int slot = -1;                    ///< group: the slot, 0 .. kSlots - 1; -1 otherwise
};

/// The ring's word, (generation << 8) | code (the overview). Plain functions, shared by the ring and its
/// tests.
namespace ring_word {

inline constexpr unsigned kGenerationShift = 8;    ///< the generation's place in the word
inline constexpr std::uint64_t kCodeMask = 255;    ///< the code's bits
inline constexpr std::uint64_t kIntervalCode = 0;  ///< RingAsk::interval

/// The code that names slot k.
[[nodiscard]] constexpr std::uint64_t slot_code(int k) noexcept { return static_cast<std::uint64_t>(k) + 1; }
/// The word after `word`, with `code`: one more generation (2^56 of them: never spent).
[[nodiscard]] constexpr std::uint64_t next(std::uint64_t word, std::uint64_t code) noexcept {
  return (((word >> kGenerationShift) + 1) << kGenerationShift) | code;
}
/// What the word asks.
[[nodiscard]] constexpr RingTarget target(std::uint64_t word) noexcept {
  const std::uint64_t code = word & kCodeMask;
  if (code == kIntervalCode) return {};
  return {RingAsk::group, static_cast<int>(code) - 1};
}

static_assert(target(0).ask == RingAsk::interval && target(next(7, kIntervalCode)).ask == RingAsk::interval);
static_assert(target(next(7, slot_code(3))).slot == 3 &&
              next(0, slot_code(0)) != next(next(0, 0), slot_code(0)));

}  // namespace ring_word

// ===========================================================================================================
// What the ring reports
// ===========================================================================================================

/// Why the ring gave up.
enum class RingOut : std::uint8_t {
  no = 0,     ///< it has not
  full = 1,   ///< a workgroup was delivered with every slot in use
  hurry = 2,  ///< more than kMaxChanges changes within a second
};

/// The ring's counts since it was made, a snapshot (each count its writer's relaxed store).
struct RingCounts {
  std::uint64_t changes = 0;    ///< deliveries that changed what the workers should be in, null among them
  std::uint64_t repeats = 0;    ///< deliveries of what was current already
  std::uint64_t dropped = 0;    ///< deliveries dropped: the one the ring gave up at, and those after it
  std::uint64_t reclaimed = 0;  ///< slots released by reclaim()
  std::uint64_t joins = 0;      ///< workers' joins that returned 0
  std::uint64_t join_failures = 0;  ///< workers' joins that returned an error (never seen through JUCE)
  std::uint64_t gave_up = 0;        ///< times it gave up
  int in_use = 0;                   ///< slots holding a workgroup now
};

// ===========================================================================================================
// WorkgroupRing
// ===========================================================================================================

/// The ring (the overview). One per real-time pool, owned by its front end (Membership holds it); workers by
/// participant index (1 ..). push() is one thread's at a time, the audio thread's; reclaim(), reopen() and
/// clear() the message thread's; the rest is each function's doc. Counter: the clock of the rate rule
/// (HardwareCounter; a test's counter can be moved).
template <GroupTraits Traits = OsGroupTraits, class Counter = HardwareCounter>
class WorkgroupRing {
 public:
  using Group = typename Traits::Group;    ///< what push() takes
  using Stored = typename Traits::Stored;  ///< a slot's copy
  using Token = typename Traits::Token;    ///< a worker's token
  /// The most participants whose place it keeps: the pools' own bound.
  static constexpr int kMaxParticipants = rt::JobPlan::kMaxParticipants;
  /// The slots (the overview: why 16).
  static constexpr int kSlots = 16;
  /// The most changes within a second; the next one makes the ring give up (the P6 plan's number).
  static constexpr int kMaxChanges = 8;
  static_assert(ring_word::slot_code(kSlots - 1) <= ring_word::kCodeMask, "a slot's code fits the word's");

  /// An empty ring: no workgroup delivered. `traits` is copied. Off the audio thread (the counter's rate may
  /// be measured here, once per process).
  explicit WorkgroupRing(const Traits& traits = Traits{}) noexcept
      : traits_(traits), second_(static_cast<std::uint64_t>(counter_info().hz)) {}
  /// clear(): no worker in it, no push to come.
  ~WorkgroupRing() { clear(); }
  WorkgroupRing(const WorkgroupRing&) = delete;
  WorkgroupRing& operator=(const WorkgroupRing&) = delete;

  // -- On the audio thread ----------------------------------------------------------------------------------

  /// The host delivered `group`, or null (no workgroup): the workers follow at their next wake. No change if
  /// it is the current one. Otherwise into the next free slot, the word moved, the slot before it retired;
  /// or the ring gives up (the overview). Never frees, blocks or waits.
  void push(const Group& group) noexcept BDSM_NONBLOCKING {
    // It gave up, and no prepare has come since.
    if (out() != RingOut::no) {
      bump(dropped_);
      return;
    }
    // This thread's own last word, or clear()'s: no other thread moves it while the host renders.
    const std::uint64_t word = word_.load(std::memory_order_relaxed);
    const RingTarget now = ring_word::target(word);
    const bool null = traits_.null(group);
    // Its own live slot, which only this thread retires: safe to read.
    if (null ? now.ask == RingAsk::interval
             : now.ask == RingAsk::group && traits_.same(slots_[at(now.slot)].group, group)) {
      bump(repeats_);
      return;
    }
    const int slot = null ? -1 : free_slot();
    if (hurried()) {
      give_up(word, RingOut::hurry);
    } else if (!null && slot < 0) {
      give_up(word, RingOut::full);
    } else {
      if (!null) {
        traits_.store(slots_[at(slot)].group, group);
        slots_[at(slot)].state.store(SlotState::live, std::memory_order_relaxed);
        next_ = (slot + 1) % kSlots;
      }
      bump(changes_);
      move(word, null ? ring_word::kIntervalCode : ring_word::slot_code(slot));
    }
  }

  // -- On a worker, on itself, outside every region ---------------------------------------------------------

  /// The ring has moved since worker w last followed it. Relaxed: a move seen late is followed one wake
  /// later.
  [[nodiscard]] bool changed(int w) const noexcept BDSM_NONBLOCKING {
    return word_.load(std::memory_order_relaxed) != workers_[at(w)].followed;
  }

  /// Worker w follows the ring: announced (the overview's handshake), it reads the word and calls
  /// `change(target)`, which leaves whatever workgroup w is in and joins the target's (leave_self,
  /// join_self); the slot in the target cannot be released until it returns.
  template <class Change>
  void sync_self(int w, Change&& change) noexcept BDSM_NONBLOCKING {
    Worker& me = workers_[at(w)];
    me.syncing.store(true, std::memory_order_seq_cst);
    const std::uint64_t word = word_.load(std::memory_order_seq_cst);
    change(ring_word::target(word));
    me.followed = word;
    // Release: a reclaim() that reads this sees the held stored in join_self or leave_self before it.
    me.syncing.store(false, std::memory_order_release);
  }

  /// Worker w joins slot `slot`'s workgroup, from inside sync_self, in no workgroup before. 0, or the
  /// error, counted: w is then in none.
  [[nodiscard]] int join_self(int w, int slot) noexcept BDSM_NONBLOCKING {
    Worker& me = workers_[at(w)];
    const int error = traits_.join(slots_[at(slot)].group, me.token);
    if (error != 0) {
      bump(me.join_failures);
      return error;
    }
    bump(me.joins);
    // Release, though nothing of this join needs it: a reclaim() that reads this slot in held, not the -1
    // leave_self() stored before it, must also see that leave as done before it releases the slot left.
    me.held.store(slot, std::memory_order_release);
    return 0;
  }

  /// Worker w leaves the slot's workgroup it is in, with its own token; nothing if it is in none.
  void leave_self(int w) noexcept BDSM_NONBLOCKING {
    Worker& me = workers_[at(w)];
    const int slot = me.held.load(std::memory_order_relaxed);
    if (slot < 0) return;
    traits_.leave(slots_[at(slot)].group, me.token);
    // After the leave (release): from here the message thread may release the slot.
    me.held.store(-1, std::memory_order_release);
  }

  /// Worker w starts afresh, in the private interval or nowhere, in no slot: it has followed nothing yet, so
  /// a workgroup delivered before it started is news. At its start.
  void begin_self(int w) noexcept { workers_[at(w)].followed = 0; }

  // -- On the message thread --------------------------------------------------------------------------------

  /// Releases every retired slot that no worker is in or may be about to join (the overview's handshake),
  /// and returns how many. Never waits: a slot it must leave is looked at again at the next call, and while
  /// another thread is in reclaim() it does nothing (a host may prepare on a thread of its own while the
  /// message thread's timer calls this). While the workers run or not.
  int reclaim() noexcept {
    if (reclaiming_.exchange(true, std::memory_order_acquire)) return 0;
    int released = 0;
    for (int k = 0; k < kSlots; ++k) {
      Slot& s = slots_[at(k)];
      if (s.state.load(std::memory_order_acquire) != SlotState::retired || in_use(k)) continue;
      traits_.clear(s.group);
      s.state.store(SlotState::free, std::memory_order_release);  // the audio thread may fill it again
      ++released;
    }
    reclaimed_.store(reclaimed_.load(std::memory_order_relaxed) + static_cast<std::uint64_t>(released),
                     std::memory_order_relaxed);
    reclaiming_.store(false, std::memory_order_release);
    return released;
  }

  /// A ring that gave up takes workgroups again, from "none delivered", which its word has said since; one
  /// that did not keeps its current workgroup (the overview: across prepares). At a prepare: no push runs.
  /// Traits that have a warm() get it called, so that the next push() takes nothing from the heap.
  void reopen() noexcept {
    if constexpr (requires { Traits::warm(); }) Traits::warm();
    if (out() == RingOut::no) return;
    out_.store(RingOut::no, std::memory_order_relaxed);
    timed_ = 0;
  }

  /// Releases every slot, the current one too, and starts from "none delivered". With no other call running
  /// and no worker in the ring: false, and nothing changed, if a worker is.
  bool clear() noexcept {
    for (const Worker& w : workers_) {
      if (w.syncing.load(std::memory_order_seq_cst) || w.held.load(std::memory_order_acquire) >= 0)
        return false;
    }
    for (Slot& s : slots_) {
      if (s.state.load(std::memory_order_acquire) == SlotState::free) continue;
      traits_.clear(s.group);
      s.state.store(SlotState::free, std::memory_order_release);
    }
    word_.store(ring_word::next(word_.load(std::memory_order_relaxed), ring_word::kIntervalCode),
                std::memory_order_seq_cst);
    out_.store(RingOut::no, std::memory_order_relaxed);
    timed_ = 0;
    return true;
  }

  // -- Reports (any thread: relaxed reads) ------------------------------------------------------------------

  /// What the workers should be in now.
  [[nodiscard]] RingTarget target() const noexcept BDSM_NONBLOCKING {
    return ring_word::target(word_.load(std::memory_order_relaxed));
  }
  /// Why the ring gave up (no: it has not, since the last reopen()).
  [[nodiscard]] RingOut out() const noexcept BDSM_NONBLOCKING { return out_.load(std::memory_order_relaxed); }
  /// The slot worker w is in now; -1: none.
  [[nodiscard]] int held(int w) const noexcept {
    return workers_[at(w)].held.load(std::memory_order_acquire);
  }
  /// The counts.
  [[nodiscard]] RingCounts counts() const noexcept {
    RingCounts c;
    c.changes = changes_.load(std::memory_order_relaxed);
    c.repeats = repeats_.load(std::memory_order_relaxed);
    c.dropped = dropped_.load(std::memory_order_relaxed);
    c.reclaimed = reclaimed_.load(std::memory_order_relaxed);
    c.gave_up = gave_up_.load(std::memory_order_relaxed);
    for (const Worker& w : workers_) {
      c.joins += w.joins.load(std::memory_order_relaxed);
      c.join_failures += w.join_failures.load(std::memory_order_relaxed);
    }
    for (const Slot& s : slots_)
      c.in_use += s.state.load(std::memory_order_relaxed) != SlotState::free ? 1 : 0;
    return c;
  }
  /// The traits (tests reach their fakes through them).
  [[nodiscard]] Traits& traits() noexcept { return traits_; }

 private:
  /// A slot's life (the overview): the audio thread moves it from free to live to retired, the message
  /// thread back to free.
  enum class SlotState : std::uint8_t {
    free = 0,     ///< empty: the audio thread may fill it
    live = 1,     ///< the current workgroup's
    retired = 2,  ///< another took its place: the message thread may release it
  };
  /// One slot, on a granule of its own.
  struct alignas(rt::kSharingGranule) Slot {
    Stored group{};  ///< the workgroup, with the ring's reference; empty if free
    std::atomic<SlotState> state{SlotState::free};  ///< its life
  };
  /// One worker's place in the ring, on a granule of its own: written by that worker.
  struct alignas(rt::kSharingGranule) Worker {
    std::atomic<bool> syncing{false};             ///< between reading the word and joining (the handshake)
    std::atomic<int> held{-1};                    ///< the slot whose workgroup it is in; -1: none
    std::uint64_t followed = 0;                   ///< the word it last followed; 0: none yet
    Token token{};                                ///< its proof of its join, for its leave
    std::atomic<std::uint64_t> joins{0};          ///< RingCounts::joins, its share
    std::atomic<std::uint64_t> join_failures{0};  ///< RingCounts::join_failures, its share
  };

  /// An index as the arrays take it. Workers are 1 .. kMaxParticipants - 1, slots 0 .. kSlots - 1.
  [[nodiscard]] static std::size_t at(int i) noexcept BDSM_NONBLOCKING {
    return static_cast<std::size_t>(std::clamp(i, 0, kMaxParticipants - 1));
  }
  /// One more in a count that one thread writes (no read-modify-write).
  static void bump(std::atomic<std::uint64_t>& n) noexcept BDSM_NONBLOCKING {
    n.store(n.load(std::memory_order_relaxed) + 1, std::memory_order_relaxed);
  }

  /// The audio thread: the next free slot after the last one filled, or -1. Acquire: the message thread's
  /// release of the slot is over.
  [[nodiscard]] int free_slot() const noexcept BDSM_NONBLOCKING {
    for (int i = 0; i < kSlots; ++i) {
      const int k = (next_ + i) % kSlots;
      if (slots_[at(k)].state.load(std::memory_order_acquire) == SlotState::free) return k;
    }
    return -1;
  }

  /// The audio thread: a change now would be more than the kMaxChanges-th within a second. Otherwise its time
  /// is kept, over the oldest. The counter measures a duration here, as it always does.
  [[nodiscard]] bool hurried() noexcept BDSM_NONBLOCKING {
    const std::uint64_t now = Counter::now();
    std::uint64_t& oldest = times_[static_cast<std::size_t>(timed_ % kMaxChanges)];
    if (timed_ >= kMaxChanges && ticks_between(oldest, now) < second_) return true;
    oldest = now;
    ++timed_;
    return false;
  }

  /// The audio thread: the word moves on from `word` to `code`, then the slot `word` named is retired.
  /// Release, after the word: a reclaim() that sees the slot retired reads the workers' announcements after
  /// the move (the overview's handshake).
  void move(std::uint64_t word, std::uint64_t code) noexcept BDSM_NONBLOCKING {
    word_.store(ring_word::next(word, code), std::memory_order_seq_cst);
    const RingTarget before = ring_word::target(word);
    if (before.ask == RingAsk::group)
      slots_[at(before.slot)].state.store(SlotState::retired, std::memory_order_release);
  }
  /// The audio thread: the ring gives up (the overview), and the workers follow it into the private interval
  /// as they would a null.
  void give_up(std::uint64_t word, RingOut why) noexcept BDSM_NONBLOCKING {
    out_.store(why, std::memory_order_relaxed);
    bump(gave_up_);
    bump(dropped_);
    move(word, ring_word::kIntervalCode);
  }

  /// The message thread: a worker is in slot k, or may be about to join it (the overview's handshake: its
  /// announcement is read before its place).
  [[nodiscard]] bool in_use(int k) const noexcept {
    for (const Worker& w : workers_) {
      if (w.syncing.load(std::memory_order_seq_cst)) return true;
      if (w.held.load(std::memory_order_acquire) == k) return true;
    }
    return false;
  }

  [[no_unique_address]] Traits traits_;  ///< the calls
  const std::uint64_t second_;           ///< a second in counter ticks (0 without a counter: no rate rule)
  // The word, which every worker reads at each wake, on a granule of its own.
  alignas(rt::kSharingGranule) std::atomic<std::uint64_t> word_{0};  ///< the overview's word
  std::atomic<RingOut> out_{RingOut::no};                            ///< out()
  // The audio thread's (reopen() and clear() write timed_ while no push runs).
  alignas(rt::kSharingGranule) int next_ = 0;       ///< where the search for a free slot starts
  std::uint64_t timed_ = 0;                         ///< changes timed since the ring opened
  std::array<std::uint64_t, kMaxChanges> times_{};  ///< the last kMaxChanges changes' times
  std::atomic<std::uint64_t> changes_{0};           ///< RingCounts::changes
  std::atomic<std::uint64_t> repeats_{0};           ///< RingCounts::repeats
  std::atomic<std::uint64_t> dropped_{0};           ///< RingCounts::dropped
  std::atomic<std::uint64_t> gave_up_{0};           ///< RingCounts::gave_up
  // The message thread's.
  alignas(rt::kSharingGranule) std::atomic<bool> reclaiming_{false};  ///< a thread is in reclaim()
  std::atomic<std::uint64_t> reclaimed_{0};                           ///< RingCounts::reclaimed
  std::array<Slot, kSlots> slots_{};                                  ///< the slots
  std::array<Worker, kMaxParticipants> workers_{};                    ///< worker w's place in workers_[w]
};

}  // namespace bdsm::pools
