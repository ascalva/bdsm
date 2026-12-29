#pragma once
// -- Plugin / Thread settings: how many threads an instance may use, and what it runs its blocks with -------
// OBJECT:    ThreadPreference, the user's choice (off, automatic, or a count); TestPool, the mode that tests
//            and CI ask for instead; ThreadSettings, both as one prepare reads them, and whether the choice
//            is read while the instance plays, too, with resolve(), which settles them from their texts; and
//            PoolPlan, what follows from them on this machine (which pool, how many participants, in which
//            class, under which rules), with plan_for().
// INVARIANT: everything here is a pure function of its arguments: no file, no environment, no system call; a
//            text that is not a setting changes nothing but the complaint; a plan never has fewer than one
//            participant, nor more than kMostThreads.
// ENFORCED:  test: test_worker_pool.cpp's "thread settings" cases (every text form, the order of the sources,
//            and plan_for over preferences, modes, machines and what an instrument asks for).
// SEE:       ADR-0003 5.5 (how many threads, and where) and 5.6 (the scheduling-class rule);
//            docs/PROGRESS.md, open question 30, its Q5 (the preference and the test mode, as decided) and
//            P6.5's entry (when the preference is read);
//            engine_processor.hpp (where the file is, and what it looks like); worker_pool.hpp (who runs the
//            plan); topology.hpp (the machine).
//
// The preference. A piano's jobs can run on several threads, and how many is the user's to say, for every
// project alike: it is not a sound setting, so it is not saved with a project or a preset, and no host
// automates it. It sits in a file of the user's (engine_processor.hpp says where):
//
//   threads = auto     as many as this machine should give, and no more than each block needs (the default)
//   threads = off      one: the host's audio thread
//   threads = 2 .. 8   up to that many (below), in light blocks too
//
// When it is read. At every prepare, which hosts make before they play; and whether a change counts while an
// instance plays as well, the user says too, beside it in the file:
//
//   threads_read = start   at a prepare only (the default)
//   threads_read = live    and twice a second while a host has the instance prepared
//
// What is read live holds from the next block on, as far as the workers made at the last prepare go: fewer
// threads, "off", and back up to as many as there were. More than that wait for the next prepare, since a
// block has no time to make a thread (ADR-0003 5.5). How it is read, start or live, is itself read at a
// prepare only.
//
// What a preference means here (plan_for). "auto" stops at the cores of one performance cluster, since
// threads that share a cache hand work over fastest, and leaves one performance core to the host: 4 on an M2
// Pro. A count may cross clusters, but leaves that core too: 8 asked for gives 7 there, which the log and
// the report say. An instrument may say with how many it goes best (Engine::threads_best()), as the piano on
// the full soundboard does with six (ADR-0021): "auto" then takes these, into the next cluster if it has to,
// as far as the cores go that the host leaves; and no count takes more, since the instrument has no use for
// them and the host may. Each is a ceiling that the pool's safety rules may lower for a while
// (participation.hpp). With one participant there is nobody to share with, so there is no pool then.
//
// The second group. An instrument may have work that is done ahead of the samples, by a group of threads of
// its own on other cores (engine.hpp): the piano on the live soundboard has it, and works best with three
// workers there. The preference speaks of the first group, whose threads share the samples. The second one
// gets what the instrument asks for, as far as the cores go that the first and the host leave: 3 beside 4 on
// an M2 Pro, none beside 7. With `threads = off` it gets none either: one thread is what the user asked for.
//
// Which pool. A host that plays live calls from a real-time thread and waits for every block, so its workers
// must be real time too and must not sleep inside a block: the real-time pool. A host that renders to a file
// says so (isNonRealtime()) and calls from an ordinary thread: the offline pool, whose workers may sleep.
//
// The test mode. A validator calls from an ordinary thread, on a machine of a few virtual cores, where the
// rules above would give the plug-in one thread until its second prepare, and fewer than a test asks for
// after it. So tests and CI may ask for a pool by name:
//
//   offline:N           the offline pool
//   realtime:N          the real-time pool with real-time workers, though the caller may be ordinary
//   realtime-normal:N   the same pool, its workers ordinary: for a system that grants no real-time class
//
// Every block then runs with exactly N participants, and no rule lowers them (worker_pool.hpp says which are
// still counted). It is for tests, not for playing: after a prepare the log says so.
//
// Sources, the first that says something first: the environment (for BDSM Piano: BDSM_PIANO_THREADS,
// BDSM_PIANO_THREADS_READ, BDSM_PIANO_TEST_POOL and BDSM_PIANO_POOL_REPORT), then the file's entries
// (threads, threads_read, test_pool, pool_report). A choice in the environment stays, read live or not: it
// wins over the file, and a running process's environment does not change. The file's last two are for a
// plug-in that runs in a process of its own, which the environment does not reach. A report's folder must
// exist: nobody makes it.
//
// Not here: reading the file and the environment (engine_processor.cpp); the pools (worker_pool.hpp).

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "bdsm/pools/thread_class.hpp"
#include "bdsm/pools/topology.hpp"

namespace bdsm::plugin {

/// The most participants an instance asks for, the caller among them, whatever it is told: the largest count
/// the preference takes, and the size its pools are built for.
inline constexpr int kMostThreads = 8;

// ===========================================================================================================
// The user's preference and the test mode, and their texts
// ===========================================================================================================

/// The user's choice (the overview).
struct ThreadPreference {
  /// How the count is chosen.
  enum class Mode : std::uint8_t {
    off,        ///< one thread: the host's
    automatic,  ///< by this machine and by each block
    count,      ///< `count`, in every block
  };
  Mode mode = Mode::automatic;  ///< the choice
  int count = 0;                ///< Mode::count: 2 .. kMostThreads; 0 otherwise
  bool operator==(const ThreadPreference&) const = default;
};

/// The test mode (the overview).
struct TestPool {
  /// Which pool, with which workers.
  enum class Mode : std::uint8_t {
    none,             ///< not in the test mode
    offline,          ///< the offline pool
    realtime,         ///< the real-time pool, its workers real time
    realtime_normal,  ///< the real-time pool, its workers ordinary
  };
  Mode mode = Mode::none;  ///< the mode
  int participants = 0;    ///< N, 1 .. kMostThreads; 0 without a mode
  bool operator==(const TestPool&) const = default;
};

/// `text` without the spaces around it, in lower case.
[[nodiscard]] inline std::string trimmed_lower(std::string_view text) {
  const auto space = [](char c) { return std::isspace(static_cast<unsigned char>(c)) != 0; };
  while (!text.empty() && space(text.front())) text.remove_prefix(1);
  while (!text.empty() && space(text.back())) text.remove_suffix(1);
  std::string out(text);
  for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return out;
}

/// One decimal digit, low .. kMostThreads; nullopt for anything else.
[[nodiscard]] constexpr std::optional<int> thread_count(std::string_view digits, int low) noexcept {
  if (digits.size() != 1 || digits[0] < '0' || digits[0] > '9') return std::nullopt;
  const int n = digits[0] - '0';
  return n >= low && n <= kMostThreads ? std::optional<int>(n) : std::nullopt;
}
static_assert(kMostThreads <= 9, "a count is one digit");

/// "off", "auto", "1" (off) or "2" .. "8", in any case, spaces around it allowed; nullopt for anything else.
[[nodiscard]] inline std::optional<ThreadPreference> parse_threads(std::string_view text) {
  using Mode = ThreadPreference::Mode;
  const std::string t = trimmed_lower(text);
  if (t == "off" || t == "1") return ThreadPreference{Mode::off, 0};
  if (t == "auto") return ThreadPreference{Mode::automatic, 0};
  if (const auto n = thread_count(t, 2)) return ThreadPreference{Mode::count, *n};
  return std::nullopt;
}

/// "start" (false) or "live" (true), in any case, spaces around it allowed; nullopt for anything else.
[[nodiscard]] inline std::optional<bool> parse_threads_read(std::string_view text) {
  const std::string t = trimmed_lower(text);
  if (t == "start") return false;
  if (t == "live") return true;
  return std::nullopt;
}

/// "offline:N", "realtime:N" or "realtime-normal:N", N from 1 to 8, or "off"; nullopt for anything else.
[[nodiscard]] inline std::optional<TestPool> parse_test_pool(std::string_view text) {
  using Mode = TestPool::Mode;
  const std::string t = trimmed_lower(text);
  if (t == "off") return TestPool{};
  const std::size_t colon = t.find(':');
  if (colon == std::string::npos) return std::nullopt;
  const std::string_view name = std::string_view(t).substr(0, colon);
  const auto n = thread_count(std::string_view(t).substr(colon + 1), 1);
  if (!n) return std::nullopt;
  if (name == "offline") return TestPool{Mode::offline, *n};
  if (name == "realtime") return TestPool{Mode::realtime, *n};
  if (name == "realtime-normal") return TestPool{Mode::realtime_normal, *n};
  return std::nullopt;
}

// ===========================================================================================================
// The settings of one prepare
// ===========================================================================================================

/// The texts of the settings, as their sources hold them; empty: that source says nothing.
struct SettingTexts {
  std::string threads;       ///< the preference
  std::string threads_read;  ///< when it is read
  std::string test_pool;     ///< the test mode
  std::string pool_report;   ///< a folder for the pool's reports
};

/// What a prepare goes by; its `threads`, what a live reading does.
struct ThreadSettings {
  ThreadPreference threads;  ///< the user's choice
  bool live = false;         ///< which is read while the instance plays, too
  TestPool test;             ///< the test mode, if one is set
  std::string report_dir;    ///< an existing folder for a report of each span between prepares; empty: none
  std::string complaint;     ///< what was not understood, for the log; empty: nothing

  /// One more thing that was not understood.
  void complain(const std::string& text) {
    if (!complaint.empty()) complaint += "; ";
    complaint += text;
  }
};

/// The settings from the environment and the file (the overview: the first source that says something wins).
/// A text that is not a setting is passed over, and named in the complaint with what would have been one.
/// `prefix`: how the environment's variables begin ("BDSM_PIANO").
[[nodiscard]] inline ThreadSettings resolve(const SettingTexts& environment, const SettingTexts& file,
                                            std::string_view prefix) {
  ThreadSettings out;
  // One setting: `text` names it in the sources, `variable` and `entry` in a complaint.
  const auto settle = [&](auto& value, std::string SettingTexts::* text, const char* variable,
                          const char* entry, const auto& parse, const char* allowed) {
    for (const auto& [source, name] : {std::pair{&environment, std::string(prefix) + variable},
                                       std::pair{&file, std::string("the settings' ") + entry}}) {
      const std::string& t = source->*text;
      if (t.empty()) continue;
      if (const auto v = parse(t)) {
        value = *v;
        return;
      }
      out.complain(name + " \"" + t + "\" is passed over: it is none of " + allowed);
    }
  };
  settle(out.threads, &SettingTexts::threads, "_THREADS", "threads", parse_threads, "auto, off, 2 to 8");
  settle(out.live, &SettingTexts::threads_read, "_THREADS_READ", "threads_read", parse_threads_read,
         "start, live");
  settle(out.test, &SettingTexts::test_pool, "_TEST_POOL", "test_pool", parse_test_pool,
         "offline:N, realtime:N, realtime-normal:N (N from 1 to 8), off");
  out.report_dir = environment.pool_report.empty() ? file.pool_report : environment.pool_report;
  return out;
}

// ===========================================================================================================
// What follows from them
// ===========================================================================================================

/// The pool an engine's jobs are bound to.
enum class PoolKind : std::uint8_t {
  none,      ///< no pool: the calling thread alone
  realtime,  ///< pools::RealtimePool<TimedSpin>
  offline,   ///< pools::OfflinePool
};

/// How the blocks after a prepare are run (the overview).
struct PoolPlan {
  PoolKind pool = PoolKind::none;                                ///< the pool
  int participants = 1;                                          ///< the caller and the workers made
  int asked = 0;                                                 ///< the count asked for; 0: none was
  bool exactly = false;                                          ///< light blocks get them all too
  bool clusters = false;                                         ///< more than one cluster has cores for
  pools::ThreadClass workers = pools::ThreadClass::interactive;  ///< the workers' class
  bool rules = true;                                             ///< the rules act (off: the test mode)
  int ahead = 0;  ///< the second group's workers; 0: no such group
  bool operator==(const PoolPlan&) const = default;
};

/// The plan for `settings` on `machine`, for a host that renders `offline` or plays live, and for an
/// instrument that has work for `ahead` workers of a second group and goes best with `best` participants, for
/// more than which it has no use (0: with one cluster's, or as many as the user says).
[[nodiscard]] constexpr PoolPlan plan_for(const ThreadSettings& settings, const pools::Topology& machine,
                                          bool offline, int ahead = 0, int best = 0) noexcept {
  PoolPlan plan;
  if (settings.test.mode != TestPool::Mode::none) {
    plan.pool = settings.test.mode == TestPool::Mode::offline ? PoolKind::offline : PoolKind::realtime;
    plan.participants = std::clamp(settings.test.participants, 1, kMostThreads);
    plan.asked = plan.participants;
    plan.exactly = true;
    plan.ahead = std::clamp(ahead, 0, plan.participants - 1);  // as many workers as the first group at most
    if (settings.test.mode == TestPool::Mode::realtime) plan.workers = pools::ThreadClass::realtime;
    plan.rules = false;
    return plan;
  }
  const int spare = std::max(1, machine.performance_cores - 1);  // one performance core stays the host's
  const int most = best > 0 ? std::min(spare, best) : spare;
  int wanted = 1;
  switch (settings.threads.mode) {
    case ThreadPreference::Mode::off:
      break;
    case ThreadPreference::Mode::automatic:
      wanted = best > 0 ? most : std::min(spare, machine.cluster_cores);
      break;
    case ThreadPreference::Mode::count:
      wanted = std::min(most, settings.threads.count);
      plan.asked = settings.threads.count;
      break;
  }
  plan.participants = std::clamp(wanted, 1, kMostThreads);
  if (plan.participants == 1) return plan;  // nobody to share with
  plan.exactly = plan.asked > 0;
  plan.clusters = plan.participants > machine.cluster_cores;
  plan.ahead = std::clamp(spare - plan.participants, 0, std::clamp(ahead, 0, kMostThreads - 1));
  plan.pool = offline ? PoolKind::offline : PoolKind::realtime;
  plan.workers = offline ? pools::ThreadClass::interactive : pools::ThreadClass::realtime;
  return plan;
}

}  // namespace bdsm::plugin
