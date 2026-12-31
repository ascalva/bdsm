// -- Bench / bdsm_threads: the job path on several cores, report only ---------------------------------------
// OBJECT:    bdsm_threads, a tool that measures the engine's jobs on a real-time pool as a plug-in runs them
//            (ADR-0003 7.5; the P3 plan, P3.6), in seven parts: "scaling", a sample's time at 1 to 6
//            participants and on the serial step, for the loads of T21's library; "worst", the longest of
//            many blocks as a share of their period, at 4 and 6; "joins", a job with next to no work, the
//            wake of the workers and the last one's arrival; "costs", the plan's cost estimates against its
//            units' times; and, asked for by name, "phases", where a sample's time goes, "board", the live
//            board's passes on a group of threads of their own, "live", the whole piano on that board, and
//            "full", the whole piano on the full soundboard in blocks of 32 samples.
//            It prints tables and, with --json, one line per run.
//            "--smoke" makes one tiny run of each.
// INVARIANT: it reports and judges nothing: it exits 0 after its rounds (1 for a bad argument, 2 where a load
//            did not build or a run was refused); each round runs every configuration once, in an order drawn
//            anew, each on threads of its own; a run the system or a job refuses is named, counted and left
//            out, and the rounds go on; but blocks that are far behind end the whole program (status 4, or 3
//            for one without an end: tests/cpp/run_guard.hpp), and what needs more threads than a program
//            may have in real time is not run; every round prints its 1-minute load, every part but "costs",
//            which has one thread, where its threads ran, and each run's line in the JSON file, written out
//            once a round, holds both and the clock of the caller's core.
// ENFORCED:  test: ctest's bdsm_threads_smoke runs "--smoke" on every platform, so the tool keeps building
//            and running; review: its numbers are report only, so check_counters.py and bench/compare.py
//            never see them (bdsm_bench holds the single-threaded entries they check).
// SEE:       crew.hpp (the participants: the pools, the caller, the workgroups), loads.hpp (what they run),
//            joins.hpp, unit_costs.hpp, phases.hpp, board.hpp, live_piano.hpp, full_piano.hpp, machine.hpp;
//            ADR-0003 3.6 and 3.7 (the prototypes' numbers these replace), 8 (deadline and CPU);
//            PROGRESS.md's P3.6 entry (the numbers, with their loads); tests/cpp/{pool_bench.cpp,
//            workgroup_bench.cpp} (the pools and the workgroups alone).
//
// How a number is made. A run is one configuration: a load, a count of participants, what the workers are in
// (crew.hpp's Arm). It makes a new pool and a new caller, paces blocks of 128 samples at 48 kHz through them,
// four jobs of 32 a block, and stops them. A pool keeps the cores the system first gave it, and a run whose
// threads span two groups of cores is slower than one whose threads share a group; so one run says how one
// placement did, and the rounds, not the blocks, are what the statistics are over: the tables give the lowest
// round and the median round, each round's own number being the median over its jobs or blocks.
//
// The serial step ("serial") and the job path at one participant ("P = 1") run in the same rounds, paced the
// same way on a thread of the same class, so the three can be compared: what the protocol costs one
// thread, and what the others give.
//
// "scaling": a job's time over its 32 samples, apart by what it held (loads.hpp's JobKind: steady, strike,
// contact), and "block", a block's over its 128: begin_block, the workers' late arrival and the schedule's
// events are in it. The CPU a sample costs in every thread, spinning included, is given in cores: at 48 kHz,
// how many cores the load keeps busy (ADR-0003 8's second number). "contact" is the median of jobs that get
// cheaper as a contact ends, so it says how two configurations compare; what a contact sample costs on the
// average, as ADR-0003 3.2 gives it, is BM_ProxyChord's in bdsm_bench, or the means in the JSON lines.
//
// The clock. A core slows down as more cores around it work, so times at different participants are not at
// one clock (machine.hpp). Every run reads the caller's after each of its blocks, and the tables give it.
//
// "worst": 1,500 blocks a run (4 s), the notes struck as the scene's schedule says; every block's time over
// the period, the rounds' blocks pooled: p50, p99, p99.9 and the longest. A second row for the blocks of an
// attack, the one with the strike in it and the two behind (kAttackBlocks): what a player waits for, and a
// load's dearest. They reach 5.3 to 8 ms past the strike, by where in its block it falls. "scaling" has them
// too, as the row "attack".
//
// "joins": joins.hpp's cluster: a sample's time, its median and 99.9th percentile; begin_block's time and
// the last worker's arrival are taken over the same blocks (their workers have parked and are woken).
//
// "phases": the same runs with every unit and wait of every participant timed (phases.hpp): for each phase
// of a sample the work all of them did and the driver's wait for the others, the rest of the driver's time,
// and e(P), the work at one participant over the work at P. The two counter reads a unit are in its times:
// the probed sample's time stands beside them, and "scaling" gives the plain one's.
//
// "board": board.hpp's live board of the real one's size. First its passes alone, by the caller (0 workers)
// and by 1 to 4 workers of a second pool: microseconds from a pass's opening to its end, over its four
// samples. Then plays of the board with a stand-in for the strings and for the threads that share the samples
// with the caller: a block's time over its samples; the caller's time at the start of a block of four
// samples, where it waits if a pass is late; the share of the passes' units that it had to do itself; and how
// often the second pool had a group of cores to itself. All of it with the passes one block ahead and with
// two. --beside,
// --visits and --ahead choose the second pool's workers, the strings' part of a sample and the look-ahead.
//
// "live": live_piano.hpp's piano in real plays, on every pair of groups that --strings and --beside name, the
// strings' threads and the board's workers: a block's time over its samples, of all blocks and of an attack's
// (kAttackBlocks), and how often the board's group had cores to itself. --plays names the plays
// (loads.hpp's kPianoPlays; "typical" and "dense" need --midi).
//
// "full": full_piano.hpp's piano in the same plays, on the one group of threads that --strings names, with
// four microphones. --table gives it the real board's table for blocks; without one the board is made up.
// --asks says which strings are asked in a block, and when (loop_strings.hpp, "Who is asked"): "ahead", as it
// is played, "struck" or "all". --along says what goes on along the strings: "none"; "rods": they hold the
// bridges that way, too; "metal": and loud ones are stretched. Its time is the caller's: it leaves a block
// when the sound is there that the host wants now, while the others finish what is heard later, and a block
// that they do not finish in time makes the next one longer. A play may be any performance here: a name that
// ends with ".mid" is a file in --midi's folder.
//
// --buffers names the host's buffers for "full", each by its samples: "128,64,1+127". A sum is a buffer that
// the host cuts, with a call for each part, as hosts do that let a parameter change between two calls; it has
// to be done by the time that one uncut has. --linger says how many seconds the piano stays awake when it has
// fallen silent ("forever": for good, as in a plug-in while its host plays). A play with pauses and
// "--linger 0" shows what the first chord after a rest costs.
//
// "home" in its table is how often one of its threads has gone home in the middle of a buffer because it had
// waited in vain (pools/block_pool.hpp). A thread that has lost its core sends another one home, and nothing
// else should: a patience that is too short shows here. --patience gives the first worker another one, in
// seconds.
//
// Loads are chosen by name (--loads): any scene of T21's library or of loads.hpp's own ("proxy_8_rows",
// "proxy_88_rows", "wired_rows_ranges", "top_chord_ff_8"), "<scene>:idle" for one without its events,
// "key_beside_key" for the job of two clusters; and the piano itself, "piano:rest", ":ring", ":chord",
// ":pedal", ":all", ":typical" and ":dense" (loads.hpp's kPianoPlays; the last two read T19's MIDI files,
// from the folder that --midi names), or "piano_whole:..." with its board in one piece, or "piano_blocks:..."
// with its strings in blocks of 16 samples (ADR-0017). No list has the piano in it: it is asked for by name.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <map>
#include <memory>
#include <random>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "bdsm/config.hpp"

#include "bdsm_threads/board.hpp"
#include "bdsm_threads/crew.hpp"
#include "bdsm_threads/full_piano.hpp"
#include "bdsm_threads/joins.hpp"
#include "bdsm_threads/live_piano.hpp"
#include "bdsm_threads/loads.hpp"
#include "bdsm_threads/machine.hpp"
#include "bdsm_threads/phases.hpp"
#include "bdsm_threads/unit_costs.hpp"
#include "t21/records.hpp"

namespace {

using namespace bdsmbench;

constexpr double kFs = 48000.0;                               ///< the loads' sample rate
constexpr int kBlock = 128;                                   ///< a block's samples
constexpr int kJobsPerBlock = kBlock / bdsm::kControlPeriod;  ///< its jobs
constexpr double kPeriodS = kBlock / kFs;                     ///< its period: 2.67 ms
constexpr int kAttackBlocks = 3;  ///< an attack: the block with a strike and the two behind it
constexpr int kAttackSamples = kAttackBlocks * kBlock;  ///< as long, in buffers of any size

// ===========================================================================================================
// What to run
// ===========================================================================================================

/// A buffer of the host's sound card, and the calls that the host cuts it into.
struct HostBuffer {
  std::string name;        ///< as --buffers has it: "128", "1+127"
  std::vector<int> calls;  ///< the samples of each call, in order: 1 to 512, Crew::kMostCalls of them at most
  int samples = 0;         ///< all of them
  [[nodiscard]] double period_s() const noexcept { return samples / kFs; }
};

/// The command line's choices (usage()).
struct Settings {
  std::vector<std::string> parts{"scaling", "worst", "joins", "costs"};  ///< which measurements
  std::vector<std::string> loads;        ///< scaling's, worst's and phases'; empty: each one's own list
  std::vector<std::string> cost_scenes;  ///< costs'; empty: its own list
  /// scaling's, joins' and phases' (0: the serial step, scaling's alone)
  std::vector<int> participants{0, 1, 2, 3, 4, 5, 6};
  std::vector<int> worst_participants{4, 6};  ///< worst's (0: the serial step)
  std::vector<int> beside{0, 1, 2, 3, 4};     ///< board's and live's: workers of the second pool
  std::vector<int> strings{1, 4};             ///< live's and full's: the threads that share a sample
  std::vector<std::string> plays{"rest", "ring", "chord", "ten"};  ///< live's and full's
  std::string table;           ///< full's: the board's table for blocks, a file; empty: made up
  std::string asks = "ahead";  ///< full's: which strings are asked: ahead, struck or all
  std::string along = "none";  ///< full's: what goes on along the strings, none, rods or metal
  /// full's: the buffers of the host's sound card
  std::vector<HostBuffer> buffers{{std::to_string(kBlock), {kBlock}, kBlock}};
  /// full's: how long the piano stays awake when it has fallen silent [s]
  double linger_s = std::numeric_limits<double>::infinity();
  double patience_s = 0.0;        ///< full's: how long the first worker waits in vain; 0: the pool's own time
  std::vector<int> visits{3, 6};  ///< board's: the strings' visits, us a sample
  std::vector<int> ahead{1, 2};   ///< board's and live's: how many blocks the passes run ahead
  std::vector<Arm> arms;          ///< the workers' workgroups, in the order printed
  int rounds = 5;                 ///< rounds of scaling, joins and phases
  int blocks = 150;               ///< blocks per run of scaling, joins and phases: 0.4 s
  int worst_rounds = 3;           ///< rounds of worst
  int worst_blocks = 1500;        ///< blocks per run of worst
  int cost_jobs = 1500;           ///< jobs of costs per scene
  std::uint64_t seed = 1;         ///< the rounds' orders
  bool single = false;            ///< the loads in float (ADR-0003 3.6's tables are float's)
  std::FILE* json = nullptr;      ///< one line per run, or null
};

/// scaling's loads: the piano's strings with the board whole and split, the wired strings (the bridge's
/// elements, the FDN, the mics) the same two ways, the piano with its hammers idle and played, the top
/// octave's chords, the two assemblies. The piano-scale strings stand in host-row order (loads.hpp).
constexpr std::array kScalingLoads{"typical_rows",      "typical_rows_ranges:idle",
                                   "wired_rows",        "wired_rows_ranges",
                                   "proxy_8_rows:idle", "proxy_88_rows:idle",
                                   "proxy_8_rows",      "proxy_8_pedal",
                                   "proxy_88_rows",     "top_chord_ff_5",
                                   "top_chord_ff_8",    "top_chord_ff_10",
                                   "wired_key",         "key_beside_key"};
/// worst's: the chord struck with 23 and with 236 contacts in the solver, during a pedal release, the pedal
/// alone, the top octave's chords.
constexpr std::array kWorstLoads{"proxy_8_rows",   "proxy_8_pedal",  "proxy_88_rows",  "typical_rows_ranges",
                                 "top_chord_ff_5", "top_chord_ff_8", "top_chord_ff_10"};
/// phases': the strings with the board whole and split, the wired ones too, every hammer idle and none; where
/// no contact is solved, so that a phase's times are those of one kind of sample.
constexpr std::array kPhaseLoads{"typical_rows",      "typical_rows_ranges:idle", "wired_rows",
                                 "wired_rows_ranges", "proxy_8_rows:idle",        "proxy_88_rows:idle"};
/// costs': a row's strings, a bank's ranges beside them, strings as units and split, the elements, groups.
constexpr std::array kCostScenes{"typical_rows",      "typical_rows_ranges", "typical_units", "typical_split",
                                 "wired_rows_ranges", "proxy_8_rows",        "shared_keys"};

// ===========================================================================================================
// Numbers
// ===========================================================================================================

/// The q-quantile of v (0 <= q <= 1; the nearest rank below; 0 of nothing: the reports leave it out).
double quantile(std::vector<double> v, double q) {
  if (v.empty()) return 0.0;
  std::sort(v.begin(), v.end());
  return v[static_cast<std::size_t>(q * static_cast<double>(v.size() - 1))];
}
double median(const std::vector<double>& v) { return quantile(v, 0.5); }

/// A configuration: a load, its participants (0: the serial step), the workers' arm (Arm::none for up to one
/// participant, which has no worker).
struct Config {
  std::string load;
  int participants = 1;
  Arm arm = Arm::none;
  [[nodiscard]] auto operator<=>(const Config&) const = default;
};

/// The jobs' times of a run by what they held, in microseconds per sample, and which blocks were an attack's.
struct JobTimes {
  std::array<std::vector<double>, kJobKinds> us;
  std::vector<double> attack_us;  ///< the times of the blocks of an attack (kAttackBlocks) [us]
  void reserve(int jobs) {
    for (auto& v : us) v.reserve(static_cast<std::size_t>(jobs));
  }
};

/// Each participant's home group in order: "E" the efficiency cores, "0" the first performance group, "1" the
/// next, "?" unknown.
std::string homes_text(const Placement& where, int participants) {
  std::string s;
  for (int p = 0; p < std::max(participants, 1); ++p) {
    const int home = where.home[static_cast<std::size_t>(p)];
    s += home < 0 ? "?" : home == 0 ? "E" : std::to_string(home - 1);
  }
  return s;
}

/// A run's common fields as a JSON object's start, without its end.
void json_run(std::FILE* f, const char* what, const Config& c, int round, double load, bool realtime,
              const BlockLog& log) {
  std::fprintf(f,
               "{\"what\":\"%s\",\"load\":\"%s\",\"p\":%d,\"arm\":\"%s\",\"round\":%d,\"load_1m\":%.2f,"
               "\"realtime\":%s,\"blocks\":%d,\"late\":%d,\"missing\":%d,\"cpu_s\":%.6g,\"wall_s\":%.6g,"
               "\"homes\":\"%s\",\"together\":%.4g,\"efficiency\":%.4g,\"mhz\":%.1f",
               what, c.load.c_str(), c.participants, arm_name(c.arm), round, load,
               realtime ? "true" : "false", log.blocks, log.late, log.missing, log.cpu_s, log.wall_s,
               homes_text(log.where, c.participants).c_str(), log.where.together, log.where.efficiency,
               log.mhz());
}
/// `"name":[p50,p99,p99.9,max,mean,count]` of v, after a comma; nothing where v is empty.
void json_quantiles(std::FILE* f, const char* name, const std::vector<double>& v) {
  if (v.empty()) return;
  double sum = 0.0;
  for (const double x : v) sum += x;
  std::fprintf(f, ",\"%s\":[%.6g,%.6g,%.6g,%.6g,%.6g,%zu]", name, quantile(v, 0.5), quantile(v, 0.99),
               quantile(v, 0.999), quantile(v, 1.0), sum / static_cast<double>(v.size()), v.size());
}

/// The rounds' values of one table: by row, by column.
class Table {
 public:
  void add(const std::string& row, int column, double value) {
    if (rows_.find(row) == rows_.end()) order_.push_back(row);
    rows_[row][column].push_back(value);
  }
  /// Every row, its values' lowest and median per column; 0's heading is "serial".
  void print(const char* title, const std::vector<int>& columns, int digits) const {
    if (order_.empty()) return;
    std::printf("\n%s\n%-32s", title, "");
    for (const int c : columns)
      std::printf(" %15s", c == 0 ? "serial" : ("P = " + std::to_string(c)).c_str());
    std::printf("\n");
    for (const std::string& r : order_) {
      std::printf("%-32s", r.c_str());
      const auto& row = rows_.at(r);
      for (const int c : columns) {
        const auto at = row.find(c);
        if (at == row.end())
          std::printf(" %15s", "-");
        else
          std::printf(" %7.*f/%7.*f", digits, quantile(at->second, 0.0), digits, median(at->second));
      }
      std::printf("\n");
    }
  }

 private:
  std::vector<std::string> order_;  ///< the rows, as first added
  std::map<std::string, std::map<int, std::vector<double>>> rows_;
};

/// `s` cut or padded to a table's row head.
std::string row_name(const std::string& load, const char* what) { return load + "  " + what; }

// ===========================================================================================================
// Runs
// ===========================================================================================================

/// Whether a run of `participants` threads and `beside` further workers may be made here (Crew::fits); a
/// word, once for each such pair, if not.
bool may_run(int participants, int beside = 0) {
  if (Crew::fits(participants, beside)) return true;
  static std::set<std::pair<int, int>> told;
  if (told.insert({participants, beside}).second) {
    std::fprintf(stderr,
                 "bdsm_threads: runs of %d threads are left out: more than this machine has CPUs, or fast "
                 "cores to spare, or than a program may have in real time (tests/cpp/run_guard.hpp)\n",
                 participants + beside);
  }
  return false;
}

/// Every configuration of `loads` at `participants`: one arm where there are workers, else none.
std::vector<Config> configurations(const std::vector<std::string>& loads,
                                   const std::vector<int>& participants, const std::vector<Arm>& arms) {
  std::vector<Config> out;
  for (const std::string& l : loads)
    for (const int p : participants) {
      if (p < 2) {
        out.push_back({l, p, Arm::none});
        continue;
      }
      if (!may_run(p)) continue;
      for (const Arm a : arms) out.push_back({l, p, a});
    }
  return out;
}

/// Names the run of `c` that `crew` could not make or end.
void complain(const Config& c, const Crew& crew) {
  std::fprintf(stderr, "bdsm_threads: %s at %d participants (%s): %s\n", c.load.c_str(), c.participants,
               arm_name(c.arm), *crew.fault() != '\0' ? crew.fault() : "the load refused the pool");
}
/// The end of a part whose runs were refused `refused` times: whether none was, with a message.
bool ended(const char* part, int refused) {
  if (refused > 0) std::fprintf(stderr, "bdsm_threads: %s: %d runs refused, in no number\n", part, refused);
  return refused == 0;
}

/// Runs `blocks` blocks of load `l` in configuration `c`: `log` its blocks, `jobs` its jobs' and its attacks'
/// times; probed, its participants' times in PhaseProbe::into. realtime: whether its threads were. False,
/// with a message, where something was refused.
bool run_load(Load& l, const Config& c, int blocks, BlockLog& log, JobTimes& jobs, bool& realtime,
              Watch watched = Watch::plain) {
  Crew crew(std::max(c.participants, 1), kPeriodS, c.arm);
  bool ok = crew.ready() && l.bind(c.participants > 0 ? &crew.pool() : nullptr, watched);
  jobs.reserve(blocks * kJobsPerBlock);
  const Stopwatch& watch = stopwatch();
  int before = l.live();
  int since_strike = kAttackBlocks;  // blocks since the last one with a strike in it
  std::vector<char> attack(static_cast<std::size_t>(blocks), 0);
  ok = ok &&
       crew.run(
           blocks,
           [&](int block) {
             PhaseProbe::keep.store(block >= 0, std::memory_order_relaxed);
             ++since_strike;
             for (int j = 0; j < kJobsPerBlock; ++j) {
               const bool struck = l.events();
               if (struck) since_strike = 0;
               const std::uint64_t t0 = watch.now();
               if (!l.job(c.participants)) return false;
               const std::uint64_t t1 = watch.now();
               const int after = l.live();
               const JobKind kind = struck                      ? JobKind::strike
                                    : before > 0 && after > 0   ? JobKind::contact
                                    : before == 0 && after == 0 ? JobKind::steady
                                                                : JobKind::edge;
               before = after;
               if (block < 0) continue;  // the warm-up: in no number, and there is no room for it
               jobs.us[static_cast<std::size_t>(kind)].push_back(watch.us(t0, t1) / bdsm::kControlPeriod);
             }
             if (block >= 0) attack[static_cast<std::size_t>(block)] = since_strike < kAttackBlocks;
             return true;
           },
           log);
  for (std::size_t b = 0; b < log.block_us.size(); ++b)
    if (attack[b] != 0) jobs.attack_us.push_back(log.block_us[b]);
  ok = l.bind(nullptr) && ok;  // before the crew goes
  realtime = crew.realtime();
  if (!ok) complain(c, crew);
  return ok;
}

/// The loads of a measurement, built once, in either precision.
class Loads {
 public:
  explicit Loads(bool single) : single_(single) {}
  /// Load `name`, or null, with a message, where it is no load or did not build.
  Load* get(const std::string& name) {
    std::unique_ptr<Load>& l = loads_[name];
    if (l == nullptr) l = single_ ? make_load<float>(name) : make_load<double>(name);
    if (l == nullptr) std::fprintf(stderr, "bdsm_threads: no load \"%s\"\n", name.c_str());
    return l.get();
  }

 private:
  bool single_;
  std::map<std::string, std::unique_ptr<Load>> loads_;
};

/// Where the threads of the runs of one arm and count of participants ran: the runs' shares, summed.
struct Homes {
  int runs = 0;
  double together = 0.0;    ///< Placement::together
  double efficiency = 0.0;  ///< Placement::efficiency
  void add(const Placement& where) {
    ++runs;
    together += where.together;
    efficiency += where.efficiency;
  }
};
using HomesTable = std::map<std::pair<Arm, int>, Homes>;
void print_homes(const HomesTable& homes) {
  std::printf("\nwhere the threads ran, over the runs\n%-5s %3s %6s  %s\n", "group", "P", "runs",
              "blocks with every thread in one group of performance cores; threads on efficiency cores");
  for (const auto& [key, h] : homes) {
    if (key.second < 2) continue;
    const double share = 100.0 / static_cast<double>(h.runs);
    std::printf("%-5s %3d %6d  %5.1f%%; %4.1f%%\n", arm_name(key.first), key.second, h.runs,
                share * h.together, share * h.efficiency);
  }
}

/// The end of a round: its line, and what it wrote sent to the files, so that a tool that is stopped leaves
/// every whole round.
void round_done(const Settings& s, int r, int rounds, double load_start) {
  std::printf("round %d of %d done (1-minute load %.2f to %.2f)\n", r + 1, rounds, load_start, load_1m());
  std::fflush(stdout);
  if (s.json != nullptr) std::fflush(s.json);
}

/// "scaling" (the file comment). False where a load did not build or a run was refused.
bool scaling(const Settings& s, Loads& loads) {
  const std::vector<std::string> names =
      !s.loads.empty() ? s.loads : std::vector<std::string>(kScalingLoads.begin(), kScalingLoads.end());
  std::vector<Config> configs = configurations(names, s.participants, s.arms);
  std::map<Arm, Table> us, cpu, mhz;
  HomesTable homes;
  int refused = 0;
  std::mt19937_64 rng(s.seed);
  std::printf("\nscaling: %d rounds of %zu runs, %d blocks of %d samples each\n", s.rounds, configs.size(),
              s.blocks, kBlock);
  for (int r = 0; r < s.rounds; ++r) {
    std::shuffle(configs.begin(), configs.end(), rng);
    const double load_start = load_1m();
    for (const Config& c : configs) {
      Load* const l = loads.get(c.load);
      if (l == nullptr) return false;
      BlockLog log;
      JobTimes jobs;
      bool realtime = false;
      const double load = load_1m();
      if (!run_load(*l, c, s.blocks, log, jobs, realtime)) {
        ++refused;
        continue;
      }
      const double block = median(log.block_us) / kBlock;
      const double samples = static_cast<double>(log.blocks) * kBlock;
      // A configuration without workers stands in every arm's table.
      for (const Arm a : c.participants < 2 ? s.arms : std::vector<Arm>{c.arm}) {
        for (int k = 0; k < kJobKinds; ++k) {
          const std::vector<double>& v = jobs.us[static_cast<std::size_t>(k)];
          if (!v.empty() && k != static_cast<int>(JobKind::edge))
            us[a].add(row_name(c.load, job_kind_name(static_cast<JobKind>(k))), c.participants, median(v));
        }
        us[a].add(row_name(c.load, "block"), c.participants, block);
        if (!jobs.attack_us.empty())
          us[a].add(row_name(c.load, "attack"), c.participants, median(jobs.attack_us) / kBlock);
        cpu[a].add(c.load, c.participants, log.cpu_s / samples * kFs);
        mhz[a].add(c.load, c.participants, log.mhz());
      }
      homes[{c.arm, c.participants}].add(log.where);
      if (s.json != nullptr) {
        json_run(s.json, "scaling", c, r, load, realtime, log);
        for (int k = 0; k < kJobKinds; ++k)
          if (!jobs.us[static_cast<std::size_t>(k)].empty())
            json_quantiles(s.json, job_kind_name(static_cast<JobKind>(k)),
                           jobs.us[static_cast<std::size_t>(k)]);
        json_quantiles(s.json, "block_us", log.block_us);
        json_quantiles(s.json, "attack_us", jobs.attack_us);
        json_quantiles(s.json, "begin_us", log.begin_us);
        json_quantiles(s.json, "last_join_us", log.last_join_us);
        json_quantiles(s.json, "wait_us", log.wait_us);
        std::fprintf(s.json, "}\n");
      }
    }
    round_done(s, r, s.rounds, load_start);
  }
  for (const Arm a : s.arms) {
    const std::string head = std::string("the workers in ") + (a == Arm::own    ? "the pool's own workgroup"
                                                               : a == Arm::host ? "the caller's workgroup"
                                                                                : "no workgroup");
    us[a].print((head + ": microseconds per sample, the lowest round / the median round").c_str(),
                s.participants, 2);
    cpu[a].print((head + ": CPU of every thread at 48 kHz, in cores").c_str(), s.participants, 2);
    mhz[a].print((head + ": the clock of the caller's core, MHz").c_str(), s.participants, 0);
  }
  print_homes(homes);
  return ended("scaling", refused);
}

/// "worst" (the file comment). False where a load did not build or a run was refused.
bool worst(const Settings& s, Loads& loads) {
  const std::vector<std::string> names =
      !s.loads.empty() ? s.loads : std::vector<std::string>(kWorstLoads.begin(), kWorstLoads.end());
  std::vector<Config> configs = configurations(names, s.worst_participants, s.arms);
  struct Row {
    std::vector<double> share;   ///< every block's, of the period
    std::vector<double> attack;  ///< the attacks' blocks' among them
    std::vector<double> mhz;     ///< every round's clock
    double cpu_s = 0.0;
    double samples = 0.0;
  };
  std::map<Config, Row> rows;
  HomesTable homes;
  int refused = 0;
  std::mt19937_64 rng(s.seed + 1);
  std::printf("\nworst: %d rounds of %zu runs, %d blocks of %d samples each\n", s.worst_rounds,
              configs.size(), s.worst_blocks, kBlock);
  for (int r = 0; r < s.worst_rounds; ++r) {
    std::shuffle(configs.begin(), configs.end(), rng);
    const double load_start = load_1m();
    for (const Config& c : configs) {
      Load* const l = loads.get(c.load);
      if (l == nullptr) return false;
      BlockLog log;
      JobTimes jobs;
      bool realtime = false;
      const double load = load_1m();
      if (!run_load(*l, c, s.worst_blocks, log, jobs, realtime)) {
        ++refused;
        continue;
      }
      Row& row = rows[c];
      for (const double x : log.block_us) row.share.push_back(1e-6 * x / kPeriodS);
      for (const double x : jobs.attack_us) row.attack.push_back(1e-6 * x / kPeriodS);
      row.mhz.push_back(log.mhz());
      row.cpu_s += log.cpu_s;
      row.samples += static_cast<double>(log.blocks) * kBlock;
      homes[{c.arm, c.participants}].add(log.where);
      if (s.json != nullptr) {
        json_run(s.json, "worst", c, r, load, realtime, log);
        std::fprintf(s.json, ",\"over\":%lld",
                     static_cast<long long>(std::count_if(log.block_us.begin(), log.block_us.end(),
                                                          [](double x) { return 1e-6 * x > kPeriodS; })));
        json_quantiles(s.json, "block_us", log.block_us);
        json_quantiles(s.json, "attack_us", jobs.attack_us);
        json_quantiles(s.json, "begin_us", log.begin_us);
        json_quantiles(s.json, "last_join_us", log.last_join_us);
        std::fprintf(s.json, "}\n");
      }
    }
    round_done(s, r, s.worst_rounds, load_start);
  }
  std::printf(
      "\na block's time as a share of its period (%.2f ms)\n"
      "%-22s %3s %-5s %8s %7s %7s %7s %7s %9s %6s %6s\n",
      1e3 * kPeriodS, "", "P", "group", "blocks", "p50", "p99", "p99.9", "max", "over", "cores", "MHz");
  // A configuration's blocks, and below them those of its attacks, whose CPU and clock are the line above's.
  const auto line = [](const std::string& name, const Config& c, const std::vector<double>& share) {
    const auto over = std::count_if(share.begin(), share.end(), [](double x) { return x > 1.0; });
    std::printf("%-22s %3d %-5s %8zu %6.1f%% %6.1f%% %6.1f%% %6.1f%% %9lld", name.c_str(), c.participants,
                c.participants < 2 ? "-" : arm_name(c.arm), share.size(), 100.0 * quantile(share, 0.5),
                100.0 * quantile(share, 0.99), 100.0 * quantile(share, 0.999), 100.0 * quantile(share, 1.0),
                static_cast<long long>(over));
  };
  for (const auto& [c, row] : rows) {
    line(c.load, c, row.share);
    std::printf(" %6.2f %6.0f\n", row.cpu_s / row.samples * kFs, median(row.mhz));
    if (row.attack.empty() || row.attack.size() == row.share.size()) continue;
    line("  its attacks", c, row.attack);
    std::printf("\n");
  }
  print_homes(homes);
  return ended("worst", refused);
}

/// "joins" (the file comment), in precision T. False where its cluster did not build or a run was refused.
template <class T>
bool joins(const Settings& s) {
  JoinLoad<T> l;
  if (!l.ready()) {
    std::fprintf(stderr, "bdsm_threads: the nearly empty cluster did not build\n");
    return false;
  }
  std::vector<int> participants;
  for (const int p : s.participants)
    if (p > 0) participants.push_back(p);
  std::vector<Config> configs = configurations({"joins"}, participants, s.arms);
  struct Row {
    std::vector<double> sample, begin, join, mhz;
  };
  std::map<Config, Row> rows;
  HomesTable homes;
  int refused = 0;
  std::mt19937_64 rng(s.seed + 2);
  std::printf("\njoins: %d rounds of %zu runs, %d blocks each\n", s.rounds, configs.size(), s.blocks);
  for (int r = 0; r < s.rounds; ++r) {
    std::shuffle(configs.begin(), configs.end(), rng);
    const double load_start = load_1m();
    for (const Config& c : configs) {
      BlockLog log;
      const double load = load_1m();
      l.stamps().reserve(static_cast<std::size_t>(s.blocks) *
                         static_cast<std::size_t>(JoinLoad<T>::kJobs * bdsm::kControlPeriod));
      Crew crew(c.participants, kPeriodS, c.arm);
      bool ok = crew.ready() && l.bind(&crew.pool());
      ok = ok && crew.run(s.blocks, [&](int block) { return l.block(c.participants, block >= 0); }, log);
      ok = l.bind(nullptr) && ok;
      if (!ok) {
        complain(c, crew);
        ++refused;
        continue;
      }
      Row& row = rows[c];
      const auto append = [](std::vector<double>& to, const std::vector<double>& from) {
        to.insert(to.end(), from.begin(), from.end());
      };
      append(row.sample, l.stamps().us());
      append(row.begin, log.begin_us);
      append(row.join, log.last_join_us);
      row.mhz.push_back(log.mhz());
      homes[{c.arm, c.participants}].add(log.where);
      if (s.json != nullptr) {
        json_run(s.json, "joins", c, r, load, crew.realtime(), log);
        json_quantiles(s.json, "sample_us", l.stamps().us());
        json_quantiles(s.json, "begin_us", log.begin_us);
        json_quantiles(s.json, "last_join_us", log.last_join_us);
        std::fprintf(s.json, "}\n");
      }
    }
    round_done(s, r, s.rounds, load_start);
  }
  std::printf(
      "\nmicroseconds: a sample of next to no work (three joins); begin_block; the last worker's arrival\n"
      "%3s %-5s   %8s %8s %8s   %8s %8s   %8s %8s   %6s\n",
      "P", "group", "p50", "p99", "p99.9", "p50", "p99", "p50", "p99", "MHz");
  for (const auto& [c, row] : rows) {
    std::printf("%3d %-5s   %8.3f %8.3f %8.3f   %8.2f %8.2f", c.participants,
                c.participants < 2 ? "-" : arm_name(c.arm), quantile(row.sample, 0.5),
                quantile(row.sample, 0.99), quantile(row.sample, 0.999), quantile(row.begin, 0.5),
                quantile(row.begin, 0.99));
    if (row.join.empty())
      std::printf("   %8s %8s", "-", "-");  // no worker, or never all of them
    else
      std::printf("   %8.2f %8.2f", quantile(row.join, 0.5), quantile(row.join, 0.99));
    std::printf("   %6.0f\n", median(row.mhz));
  }
  print_homes(homes);
  return ended("joins", refused);
}

/// Whether a probed job gives the serial step's bits: load `name` stepped once by `participants` under
/// PhaseProbe and once, built the same, serially, every quantity of the two final states hashed (T21's
/// records). False, with a message, where they differ or something was refused.
template <class T>
bool probes_keep_the_bits(const std::string& name, int participants) {
  auto a = make_scene<T>(name);
  auto b = make_scene<T>(name);
  if (a == nullptr || b == nullptr) return false;
  SceneLoad<T> probed(std::move(a), true), plain(std::move(b), true);
  PhaseTimes times;
  PhaseProbe::into = &times;
  BlockLog log;
  JobTimes jobs;
  bool realtime = false;
  constexpr int kBlocks = 8;
  const Config c{name, participants, Arm::none};
  bool ok = run_load(probed, c, kBlocks, log, jobs, realtime, Watch::probed);
  PhaseProbe::into = nullptr;
  const bdsm::DenormalGuard guard;  // as the crew's caller steps
  for (int j = 0; ok && j < (Crew::kWarmBlocks + kBlocks) * kJobsPerBlock; ++j) {
    (void)plain.events();
    ok = plain.job(0);
  }
  const bdsm::t21::Recorder<T> x(probed.scene().parts()), y(plain.scene().parts());
  std::vector<std::uint64_t> hx(x.final_words()), hy(y.final_words());
  ok = ok && x.same_layouts(y) && x.hash_final(hx) && y.hash_final(hy) && hx == hy;
  if (!ok)
    std::fprintf(stderr, "bdsm_threads: %s: the probed job and the serial step differ\n", name.c_str());
  return ok;
}

/// "phases" (the file comment), in precision T. False where a load did not build, a run was refused, or a
/// probe changed a bit.
template <class T>
bool phases(const Settings& s, Loads& loads) {
  const std::vector<std::string> names =
      !s.loads.empty() ? s.loads : std::vector<std::string>(kPhaseLoads.begin(), kPhaseLoads.end());
  std::vector<int> participants;
  for (const int p : s.participants)
    if (p > 0) participants.push_back(p);
  if (participants.empty()) {  // the serial step has no phases: --participants 0 alone leaves nothing to time
    std::fprintf(stderr, "bdsm_threads: phases needs a number of participants above 0\n");
    return false;
  }
  int most = 1;  // the most of them that may run here
  for (const int p : participants)
    if (may_run(p)) most = std::max(most, p);
  if (!probes_keep_the_bits<T>("proxy_8_pedal", most) || !probes_keep_the_bits<T>("wired_key", most))
    return false;
  std::vector<Config> configs = configurations(names, participants, s.arms);
  std::map<Config, std::vector<PhaseSums>> rows;
  std::map<Config, std::vector<double>> clocks;
  HomesTable homes;
  int refused = 0;
  std::mt19937_64 rng(s.seed + 3);
  std::printf("\nphases: %d rounds of %zu runs, %d blocks of %d samples each\n", s.rounds, configs.size(),
              s.blocks, kBlock);
  for (int r = 0; r < s.rounds; ++r) {
    std::shuffle(configs.begin(), configs.end(), rng);
    const double load_start = load_1m();
    for (const Config& c : configs) {
      Load* const l = loads.get(c.load);
      if (l == nullptr) return false;
      const auto times = std::make_unique<PhaseTimes>();
      PhaseProbe::into = times.get();
      BlockLog log;
      JobTimes jobs;
      bool realtime = false;
      const double load = load_1m();
      const bool ok = run_load(*l, c, s.blocks, log, jobs, realtime, Watch::probed);
      PhaseProbe::into = nullptr;
      if (!ok) {
        ++refused;
        continue;
      }
      double job_us = 0.0;
      for (const std::vector<double>& v : jobs.us)
        for (const double x : v) job_us += x * bdsm::kControlPeriod;
      const PhaseSums sums(*times, c.participants, static_cast<double>(log.blocks) * kBlock, job_us);
      rows[c].push_back(sums);
      clocks[c].push_back(log.mhz());
      homes[{c.arm, c.participants}].add(log.where);
      if (s.json == nullptr) continue;
      json_run(s.json, "phases", c, r, load, realtime, log);
      std::fprintf(s.json, ",\"sample\":%.6g,\"rest\":%.6g,\"idle\":%.6g,\"phases\":{", sums.sample,
                   sums.rest, sums.idle);
      const char* comma = "";
      for (std::size_t k = 0; k < sums.work.size(); ++k) {
        if (sums.work[k] == 0.0) continue;
        std::fprintf(s.json, "%s\"%s\":[%.6g,%.6g,%.6g]", comma, phase_name(static_cast<bdsm::JobPhase>(k)),
                     sums.work[k], sums.driver[k], sums.wait[k]);
        comma = ",";
      }
      std::fprintf(s.json, "}}\n");
    }
    round_done(s, r, s.rounds, load_start);
  }
  // Per load and arm: a line per phase, the medians over the rounds, participants across.
  const auto mid = [](const std::vector<PhaseSums>& v, auto&& field) {
    std::vector<double> x;
    for (const PhaseSums& p : v) x.push_back(field(p));
    return median(x);
  };
  const auto all = [](const PhaseSums& p) {
    double sum = 0.0;
    for (const double x : p.work) sum += x;
    return sum;
  };
  for (const std::string& name : names)
    for (const Arm a : s.arms) {
      std::printf("\n%s, the workers in %s: microseconds a sample, probed, the median round\n%-16s",
                  name.c_str(),
                  a == Arm::own    ? "the pool's workgroup"
                  : a == Arm::host ? "the caller's"
                                   : "none",
                  "");
      std::vector<const std::vector<PhaseSums>*> at;
      for (const int p : participants) {
        const auto row = rows.find(Config{name, p, p < 2 ? Arm::none : a});
        at.push_back(row == rows.end() ? nullptr : &row->second);
        std::printf(" %15s", ("P = " + std::to_string(p)).c_str());
      }
      const auto line = [&](const char* head, auto&& cell) {
        std::printf("\n%-16s", head);
        for (const std::vector<PhaseSums>* v : at) {
          if (v == nullptr)
            std::printf(" %15s", "-");
          else
            cell(*v);
        }
      };
      std::printf("\n%-16s %s", "phase", "the work of all / the driver's wait for the others");
      for (std::size_t k = 0; k < static_cast<std::size_t>(bdsm::kJobPhases); ++k) {
        bool runs = false;
        for (const std::vector<PhaseSums>* v : at)
          runs = runs || (v != nullptr && mid(*v, [k](const PhaseSums& p) { return p.work[k]; }) > 0.0);
        if (!runs) continue;
        line(phase_name(static_cast<bdsm::JobPhase>(k)), [&](const std::vector<PhaseSums>& v) {
          std::printf(" %8.3f/%6.3f", mid(v, [k](const PhaseSums& p) { return p.work[k]; }),
                      mid(v, [k](const PhaseSums& p) { return p.wait[k]; }));
        });
      }
      const double alone = at.front() != nullptr ? mid(*at.front(), all) : 0.0;
      line("e(P)", [&](const std::vector<PhaseSums>& v) { std::printf(" %15.3f", alone / mid(v, all)); });
      line("the driver's rest", [&](const std::vector<PhaseSums>& v) {
        std::printf(" %15.3f", mid(v, [](const PhaseSums& p) { return p.rest; }));
      });
      line("the others idle", [&](const std::vector<PhaseSums>& v) {
        std::printf(" %15.3f", mid(v, [](const PhaseSums& p) { return p.idle; }));
      });
      line("a sample", [&](const std::vector<PhaseSums>& v) {
        std::printf(" %15.3f", mid(v, [](const PhaseSums& p) { return p.sample; }));
      });
      std::printf("\n%-16s", "the clock, MHz");
      for (const int p : participants) {
        const auto row = clocks.find(Config{name, p, p < 2 ? Arm::none : a});
        std::printf(" %15.0f", row == clocks.end() ? 0.0 : median(row->second));
      }
      std::printf("\n");
    }
  print_homes(homes);
  return ended("phases", refused);
}

/// "costs" (the file comment), in precision T. False where a scene is no cluster scene or a job was refused.
template <class T>
bool costs(const Settings& s) {
  const std::vector<std::string> names =
      !s.cost_scenes.empty() ? s.cost_scenes
                             : std::vector<std::string>(kCostScenes.begin(), kCostScenes.end());
  std::printf("\ncosts: %d jobs of %d samples per scene (1-minute load %.2f)\n", s.cost_jobs,
              bdsm::kControlPeriod, load_1m());
  for (const std::string& n : names) {
    if (unit_costs<T>(n, s.cost_jobs, s.json)) continue;
    std::fprintf(stderr, "bdsm_threads: no cluster scene \"%s\", or a job of it was refused\n", n.c_str());
    return false;
  }
  return true;
}

/// "board" (the file comment), with the passes `ahead` blocks ahead. False where the board did not build or a
/// run was refused.
bool board(const Settings& s, int ahead) {
  BoardLoad l(ahead);
  if (!l.ready()) {
    std::fprintf(stderr, "bdsm_threads: the live board did not build\n");
    return false;
  }
  using Play = BoardLoad::Play;
  std::vector<Play> plays;
  for (const int w : s.beside)
    if (may_run(1, w)) plays.push_back({w, 0.0, true});
  for (const int w : s.beside)
    for (const int us : s.visits)
      if (may_run(1, w)) plays.push_back({w, static_cast<double>(us), false});
  struct Row {
    std::vector<double> pass, edge, block, apart, mhz;
    std::int64_t units = 0, left = 0;
  };
  std::map<Play, Row> rows;
  int refused = 0;
  std::mt19937_64 rng(s.seed + 5);
  std::printf("\nboard, looking %d of its blocks ahead: %d rounds of %zu runs, %d blocks each\n", ahead,
              s.rounds, plays.size(), s.blocks);
  for (int r = 0; r < s.rounds; ++r) {
    std::shuffle(plays.begin(), plays.end(), rng);
    const double load_start = load_1m();
    for (const Play& p : plays) {
      BlockLog log;
      BoardLoad::Times times;
      times.reserve(static_cast<std::size_t>(s.blocks) * kBlock / bdsm::LiveBody::kSamples);
      const double load = load_1m();
      const Config c{"board", 1, p.beside > 0 ? s.arms.front() : Arm::none};
      Crew crew(1, kPeriodS, c.arm, p.beside);
      bool ok = crew.ready() && l.bind(crew, p);
      ok = ok && crew.run(s.blocks, [&](int b) { return l.block(crew, p, kBlock, b >= 0, times); }, log);
      l.unbind();
      if (!ok) {
        complain(c, crew);
        ++refused;
        continue;
      }
      Row& row = rows[p];
      const auto append = [](std::vector<double>& to, const std::vector<double>& from, double over) {
        for (const double x : from) to.push_back(x / over);
      };
      append(row.pass, times.pass_us, bdsm::LiveBody::kSamples);
      append(row.edge, times.edge_us, 1.0);
      append(row.block, log.block_us, kBlock);
      row.units += times.units, row.left += times.left;
      row.apart.push_back(log.apart), row.mhz.push_back(log.mhz());
      if (s.json != nullptr) {
        json_run(s.json, "board", c, r, load, crew.realtime(), log);
        std::fprintf(s.json,
                     ",\"ahead\":%d,\"beside\":%d,\"visits_us\":%g,\"alone\":%s,\"apart\":%.4g,"
                     "\"units\":%lld,\"left\":%lld",
                     ahead, p.beside, p.visits_us, p.alone ? "true" : "false", log.apart,
                     static_cast<long long>(times.units), static_cast<long long>(times.left));
        json_quantiles(s.json, "pass_us", times.pass_us);
        json_quantiles(s.json, "edge_us", times.edge_us);
        json_quantiles(s.json, "block_us", log.block_us);
        std::fprintf(s.json, "}\n");
      }
    }
    round_done(s, r, s.rounds, load_start);
  }
  std::printf("\nthe passes alone, microseconds a sample\n%-8s %8s %8s %8s %8s %6s\n", "workers", "lowest",
              "p50", "p99", "longest", "MHz");
  for (const auto& [p, row] : rows)
    if (p.alone)
      std::printf("%-8d %8.2f %8.2f %8.2f %8.2f %6.0f\n", p.beside, quantile(row.pass, 0.0),
                  quantile(row.pass, 0.5), quantile(row.pass, 0.99), quantile(row.pass, 1.0),
                  median(row.mhz));
  std::printf(
      "\nplays: the second pool's workers, the strings' visits; a block over its samples; the caller at the\n"
      "start of four samples; the passes' units left to it; the second pool apart\n"
      "%7s %6s   %7s %7s %7s   %7s %7s %7s   %6s %6s %6s\n",
      "workers", "visits", "p50", "p99", "longest", "p50", "p99", "longest", "left", "apart", "MHz");
  for (const auto& [p, row] : rows) {
    if (p.alone) continue;
    std::printf(
        "%7d %6.0f   %7.2f %7.2f %7.2f   %7.2f %7.2f %7.2f   %5.1f%% %5.0f%% %6.0f\n", p.beside, p.visits_us,
        quantile(row.block, 0.5), quantile(row.block, 0.99), quantile(row.block, 1.0),
        quantile(row.edge, 0.5), quantile(row.edge, 0.99), quantile(row.edge, 1.0),
        100.0 * static_cast<double>(row.left) / static_cast<double>(std::max<std::int64_t>(row.units, 1)),
        100.0 * median(row.apart), median(row.mhz));
  }
  return ended("board", refused);
}

/// "live" (the file comment), with the passes `ahead` blocks ahead. False where the piano or a play was not
/// built or a run was refused.
bool live(const Settings& s, int ahead) {
  LivePianoLoad piano(ahead);
  if (!piano.ready()) {
    std::fprintf(stderr, "bdsm_threads: the live piano did not build\n");
    return false;
  }
  // 1. The runs: every play with every pair of groups that the machine has cores for. A group for the board
  //    has two workers at least: one alone takes longer for a pass than there is.
  struct Run {
    std::string name;
    LivePianoLoad::Threads threads;
    [[nodiscard]] auto operator<=>(const Run&) const = default;
  };
  std::vector<Run> runs;
  for (const std::string& name : s.plays) {
    const auto play = std::find_if(std::begin(kPianoPlays), std::end(kPianoPlays),
                                   [&](const PianoPlay& x) { return x.name == name; });
    if (play == std::end(kPianoPlays) || !PianoMessages(*play).ready()) {
      std::fprintf(stderr, "bdsm_threads: no play \"%s\", or no file for it\n", name.c_str());
      return false;
    }
    for (const int strings : s.strings)
      for (const int beside : s.beside)
        if (strings >= 1 && strings <= LivePianoLoad::kMostStrings && beside < LivePianoLoad::kMostBoard &&
            beside != 1 && may_run(strings, beside))
          runs.push_back({name, {strings, beside}});
  }
  // 2. The rounds.
  struct Row {
    std::vector<double> block, attack, apart, mhz;
  };
  std::map<Run, Row> rows;
  int refused = 0;
  std::mt19937_64 rng(s.seed + 6);
  std::printf("\nlive, the board's passes %d of its blocks ahead: %d rounds of %zu runs, %d blocks each\n",
              ahead, s.rounds, runs.size(), s.blocks);
  for (int r = 0; r < s.rounds; ++r) {
    std::shuffle(runs.begin(), runs.end(), rng);
    const double load_start = load_1m();
    for (const Run& x : runs) {
      PianoMessages messages(*std::find_if(std::begin(kPianoPlays), std::end(kPianoPlays),
                                           [&](const PianoPlay& p) { return p.name == x.name; }));
      const double load = load_1m();
      const Config c{"live:" + x.name, x.threads.strings,
                     x.threads.strings > 1 || x.threads.beside > 0 ? s.arms.front() : Arm::none};
      Crew crew(x.threads.strings, kPeriodS, c.arm, x.threads.beside);
      BlockLog log;
      std::vector<double> attack;
      attack.reserve(static_cast<std::size_t>(s.blocks));
      std::vector<char> in_attack(static_cast<std::size_t>(s.blocks), 0);
      int since_strike = kAttackBlocks;
      bool ok = crew.ready() && piano.bind(crew, x.threads);
      ok = ok && crew.run(
                     s.blocks,
                     [&](int b) {
                       bool struck = false;
                       if (!piano.block(crew, messages, kBlock, struck)) return false;
                       since_strike = struck ? 0 : since_strike + 1;
                       if (b >= 0) in_attack[static_cast<std::size_t>(b)] = since_strike < kAttackBlocks;
                       return true;
                     },
                     log);
      piano.unbind();
      if (!ok) {
        complain(c, crew);
        ++refused;
        continue;
      }
      Row& row = rows[x];
      for (std::size_t b = 0; b < log.block_us.size(); ++b) {
        const double us = log.block_us[b] / kBlock;
        row.block.push_back(us);
        if (in_attack[b] != 0) row.attack.push_back(us), attack.push_back(us);
      }
      row.apart.push_back(log.apart), row.mhz.push_back(log.mhz());
      if (s.json != nullptr) {
        json_run(s.json, "live", c, r, load, crew.realtime(), log);
        std::fprintf(s.json, ",\"ahead\":%d,\"beside\":%d,\"apart\":%.4g", ahead, x.threads.beside,
                     log.apart);
        json_quantiles(s.json, "block_us", log.block_us);
        json_quantiles(s.json, "attack_us", attack);
        std::fprintf(s.json, "}\n");
      }
    }
    round_done(s, r, s.rounds, load_start);
  }
  // 3. The table.
  std::printf(
      "\na block over its samples, microseconds: of all blocks, and of an attack's; the board's group apart\n"
      "%-10s %7s %5s   %7s %7s %7s   %7s %7s %7s   %6s %6s\n",
      "play", "strings", "board", "p50", "p99", "longest", "p50", "p99", "longest", "apart", "MHz");
  for (const auto& [x, row] : rows)
    std::printf("%-10s %7d %5d   %7.2f %7.2f %7.2f   %7.2f %7.2f %7.2f   %5.0f%% %6.0f\n", x.name.c_str(),
                x.threads.strings, x.threads.beside, quantile(row.block, 0.5), quantile(row.block, 0.99),
                quantile(row.block, 1.0), quantile(row.attack, 0.5), quantile(row.attack, 0.99),
                quantile(row.attack, 1.0), 100.0 * median(row.apart), median(row.mhz));
  return ended("live", refused);
}

/// "full" (the file comment). False where the piano or a play was not built or a run was refused.
bool full(const Settings& s) {
  using Asks = bdsm::LoopStrings::Asks;
  const Asks asks = s.asks == "ahead" ? Asks::ahead : s.asks == "struck" ? Asks::struck : Asks::all;
  FullPianoLoad piano(s.table, asks, s.along != "none", s.along == "metal");
  if (!piano.ready()) {
    std::fprintf(stderr, "bdsm_threads: the full piano did not build\n");
    return false;
  }
  // 1. The runs: every play in every buffer, on every number of threads that the machine has cores for.
  struct Run {
    std::string name;
    std::size_t buffer = 0;  ///< of the settings'
    int threads = 1;
    [[nodiscard]] auto operator<=>(const Run&) const = default;
  };
  const auto play_of = [](const std::string& name) {
    const auto* const known = std::find_if(std::begin(kPianoPlays), std::end(kPianoPlays),
                                           [&](const PianoPlay& x) { return x.name == name; });
    if (known != std::end(kPianoPlays)) return *known;
    return PianoPlay{.name = name, .notes = {}, .pedal = false, .file = name.c_str()};
  };
  std::vector<Run> runs;
  for (const std::string& name : s.plays) {
    if (!PianoMessages(play_of(name)).ready()) {
      std::fprintf(stderr, "bdsm_threads: no play \"%s\", or no file for it\n", name.c_str());
      return false;
    }
    for (std::size_t b = 0; b < s.buffers.size(); ++b)
      for (const int threads : s.strings)
        if (threads >= 1 && threads <= FullPianoLoad::kMostThreads && may_run(threads, 0))
          runs.push_back({name, b, threads});
  }
  // 2. The rounds.
  struct Row {
    std::vector<double> block, attack, mhz;
    int late = 0, blocks = 0;
    std::uint64_t went_home = 0;
  };
  std::map<Run, Row> rows;
  int refused = 0;
  std::mt19937_64 rng(s.seed + 7);
  std::printf("\nfull, on %s, along: %s, asked: %s, awake %s; %d rounds of %zu runs, %d buffers each\n",
              piano.text().c_str(), s.along.c_str(), s.asks.c_str(),
              std::isinf(s.linger_s) ? "for ever" : ("for " + std::to_string(s.linger_s) + " s").c_str(),
              s.rounds, runs.size(), s.blocks);
  for (int r = 0; r < s.rounds; ++r) {
    std::shuffle(runs.begin(), runs.end(), rng);
    const double load_start = load_1m();
    for (const Run& x : runs) {
      PianoMessages messages(play_of(x.name));
      const double load = load_1m();
      const HostBuffer& buffer = s.buffers[x.buffer];
      const Config c{"full:" + x.name, x.threads, x.threads > 1 ? s.arms.front() : Arm::none};
      Crew crew(x.threads, buffer.period_s(), c.arm, 0, s.patience_s);
      BlockLog log;
      std::vector<double> attack;
      attack.reserve(static_cast<std::size_t>(s.blocks));
      std::vector<char> in_attack(static_cast<std::size_t>(s.blocks), 0);
      int since_strike = kAttackSamples;  // samples since the last buffer with a strike began
      bool ok = crew.ready() && piano.bind(crew, x.threads, s.linger_s);
      ok = ok && crew.run(
                     s.blocks,
                     [&](int b) {
                       bool struck = false;
                       for (const int n : buffer.calls) {
                         bool now = false;
                         if (!piano.call(crew, messages, n, now)) return false;
                         struck = struck || now;
                       }
                       since_strike = struck ? 0 : std::min(since_strike + buffer.samples, kAttackSamples);
                       if (b >= 0) in_attack[static_cast<std::size_t>(b)] = since_strike < kAttackSamples;
                       return true;
                     },
                     log, true);
      piano.unbind();
      if (!ok) {
        complain(c, crew);
        ++refused;
        continue;
      }
      Row& row = rows[x];
      for (std::size_t b = 0; b < log.block_us.size(); ++b) {
        const double us = log.block_us[b] / buffer.samples;
        row.block.push_back(us);
        row.late += log.block_us[b] > 1e6 * buffer.period_s() ? 1 : 0;
        if (in_attack[b] != 0) row.attack.push_back(us), attack.push_back(us);
      }
      row.blocks += log.blocks;
      row.went_home += log.went_home;
      row.mhz.push_back(log.mhz());
      if (s.json != nullptr) {
        json_run(s.json, "full", c, r, load, crew.realtime(), log);
        std::fprintf(s.json,
                     ",\"along\":\"%s\",\"buffer\":\"%s\",\"linger_s\":%.4g,\"patience_s\":%.4g,"
                     "\"went_home\":%llu",
                     s.along.c_str(), buffer.name.c_str(), std::isinf(s.linger_s) ? -1.0 : s.linger_s,
                     s.patience_s, static_cast<unsigned long long>(log.went_home));
        json_quantiles(s.json, "block_us", log.block_us);
        json_quantiles(s.json, "attack_us", attack);
        std::fprintf(s.json, "}\n");
      }
    }
    round_done(s, r, s.rounds, load_start);
  }
  // 3. The table.
  std::printf(
      "\na buffer over its samples, microseconds, of which there are %.2f: of all, and of an attack's\n"
      "%-14s %-12s %7s   %7s %7s %7s %7s   %7s %7s %7s   %12s %5s %6s\n",
      1e6 / kFs, "play", "buffer", "threads", "p50", "p99", "p99.9", "longest", "p50", "p99", "longest",
      "late", "home", "MHz");
  for (const auto& [x, row] : rows)
    std::printf("%-14s %-12s %7d   %7.2f %7.2f %7.2f %7.2f   %7.2f %7.2f %7.2f   %5d/%6d %5llu %6.0f\n",
                x.name.c_str(), s.buffers[x.buffer].name.c_str(), x.threads, quantile(row.block, 0.5),
                quantile(row.block, 0.99), quantile(row.block, 0.999), quantile(row.block, 1.0),
                quantile(row.attack, 0.5), quantile(row.attack, 0.99), quantile(row.attack, 1.0), row.late,
                row.blocks, static_cast<unsigned long long>(row.went_home), median(row.mhz));
  return ended("full", refused);
}

// ===========================================================================================================
// The command line
// ===========================================================================================================

void usage() {
  std::fprintf(
      stderr,
      "usage: bdsm_threads [--smoke] [--parts scaling,worst,joins,costs,phases,board,live,full]\n"
      "                  [--loads NAME,...]\n"
      "                  [--participants 0,1,...] [--worst-participants 4,8] [--arms own,none,host]\n"
      "                  [--rounds N] [--blocks N] [--worst-rounds N] [--worst-blocks N]\n"
      "                  [--cost-scenes NAME,...] [--cost-jobs N] [--seed N] [--float] [--json FILE]\n"
      "                  [--midi FOLDER] [--beside 0,1,...] [--visits 3,6] [--ahead 1,2]\n"
      "                  [--strings 1,4] [--plays rest,ring,chord,ten] [--table FILE]\n"
      "                  [--asks ahead|struck|all] [--buffers 128,64,1+127,...] [--linger SECONDS|forever]\n"
      "                  [--patience SECONDS] [--along none|rods|metal]\n"
      "participants 0: the serial step. A load is a scene of T21's library, <scene>:idle,\n"
      "top_chord_ff_8, key_beside_key, or the piano: piano:rest, :ring, :chord, :pedal, :all, and with\n"
      "T19's MIDI files in FOLDER :typical, :dense (piano_whole: for its board in one piece,\n"
      "piano_blocks: for its strings in blocks).\n");
}

/// The comma-separated parts of `list`.
std::vector<std::string> split(const std::string& list) {
  std::vector<std::string> out;
  for (std::size_t at = 0; at <= list.size();) {
    const std::size_t comma = std::min(list.find(',', at), list.size());
    if (comma > at) out.push_back(list.substr(at, comma - at));
    at = comma + 1;
  }
  return out;
}

/// A buffer from its name, "128" or a sum of calls, "1+127"; false for one that is none, or that has a call
/// of more samples than the piano takes at once, or too many calls.
bool parse_buffer(const std::string& name, HostBuffer& out) {
  out = HostBuffer{name, {}, 0};
  for (std::size_t at = 0; at <= name.size();) {
    const std::size_t plus = std::min(name.find('+', at), name.size());
    const int n = std::atoi(name.substr(at, plus - at).c_str());
    if (n < 1 || n > 512) return false;
    out.calls.push_back(n);
    out.samples += n;
    at = plus + 1;
  }
  return out.calls.size() <= static_cast<std::size_t>(Crew::kMostCalls);
}

/// The command line into s; false for one usage() should answer.
bool parse(int argc, char** argv, Settings& s) {
  const auto numbers = [](const std::string& list, int lowest, std::vector<int>& out) {
    out.clear();
    for (const std::string& x : split(list)) {
      const int n = std::atoi(x.c_str());
      if (n < lowest || n > kMaxParticipants || (n == 0 && x != "0")) return false;
      out.push_back(n);
    }
    return !out.empty();
  };
  for (int i = 1; i < argc; ++i) {
    const std::string a = argv[i];
    if (a == "--smoke") {
      // One tiny run of each part: a cluster scene, an assembly, the job of two clusters and the piano, at
      // one and two participants (one where there is no second core).
      s.parts = {"scaling", "worst", "joins", "costs", "phases", "board", "live", "full"};
      s.loads = {"proxy_8_pedal", "wired_key", "key_beside_key", "piano:pedal"};
      s.plays = {"ten"};
      s.buffers = {{"1+127", {1, 127}, 128}};
      s.cost_scenes = {"proxy_8_pedal"};
      s.participants = {0, 1, 2};
      s.worst_participants = {2};
      s.beside = {0, 1};
      s.visits = {1};
      s.ahead = {2};
      s.rounds = s.worst_rounds = 1;
      s.blocks = s.worst_blocks = 2;
      s.cost_jobs = 2;
      continue;
    }
    if (a == "--float") {
      s.single = true;
      continue;
    }
    if (i + 1 == argc) return false;
    const std::string v = argv[++i];
    int* const count = a == "--rounds"         ? &s.rounds
                       : a == "--blocks"       ? &s.blocks
                       : a == "--worst-rounds" ? &s.worst_rounds
                       : a == "--worst-blocks" ? &s.worst_blocks
                       : a == "--cost-jobs"    ? &s.cost_jobs
                                               : nullptr;
    if (count != nullptr) {
      *count = std::atoi(v.c_str());
      if (*count < 1 || *count > 1'000'000) return false;
    } else if (a == "--parts") {
      s.parts = split(v);
      for (const std::string& p : s.parts)
        if (p != "scaling" && p != "worst" && p != "joins" && p != "costs" && p != "phases" && p != "board" &&
            p != "live" && p != "full")
          return false;
    } else if (a == "--loads") {
      s.loads = split(v);
    } else if (a == "--plays") {
      s.plays = split(v);
    } else if (a == "--cost-scenes") {
      s.cost_scenes = split(v);
    } else if (a == "--participants") {
      if (!numbers(v, 0, s.participants)) return false;
    } else if (a == "--worst-participants") {
      if (!numbers(v, 0, s.worst_participants)) return false;
    } else if (a == "--beside") {
      if (!numbers(v, 0, s.beside)) return false;
    } else if (a == "--strings") {
      if (!numbers(v, 1, s.strings)) return false;
    } else if (a == "--visits") {
      if (!numbers(v, 0, s.visits)) return false;
    } else if (a == "--ahead") {
      if (!numbers(v, 1, s.ahead)) return false;
    } else if (a == "--arms") {
      s.arms.clear();
      for (const std::string& x : split(v)) {
        Arm arm{};
        if (!parse_arm(x, arm)) return false;
        s.arms.push_back(arm);
      }
    } else if (a == "--seed") {
      s.seed = std::strtoull(v.c_str(), nullptr, 10);
    } else if (a == "--midi") {
      PianoFiles::folder = v;
    } else if (a == "--table") {
      s.table = v;
    } else if (a == "--asks") {
      if (v != "all" && v != "struck" && v != "ahead") return false;
      s.asks = v;
    } else if (a == "--along") {
      if (v != "none" && v != "rods" && v != "metal") return false;
      s.along = v;
    } else if (a == "--buffers") {
      s.buffers.clear();
      for (const std::string& x : split(v)) {
        HostBuffer buffer;
        if (!parse_buffer(x, buffer)) return false;
        s.buffers.push_back(buffer);
      }
      if (s.buffers.empty()) return false;
    } else if (a == "--linger") {
      s.linger_s = v == "forever" ? std::numeric_limits<double>::infinity() : std::atof(v.c_str());
    } else if (a == "--patience") {
      s.patience_s = std::atof(v.c_str());
      if (!(s.patience_s >= 0.0)) return false;
    } else if (a == "--json") {
      s.json = std::fopen(v.c_str(), "w");
      if (s.json == nullptr) return false;
    } else {
      return false;
    }
  }
  return true;
}

}  // namespace

int main(int argc, char** argv) {
  Settings s;
#if defined(__APPLE__)
  s.arms = {Arm::own, Arm::none};
#else
  s.arms = {Arm::none};
#endif
  if (!parse(argc, argv, s)) {
    usage();
    return 1;
  }
  bdsmtest::one_program_at_a_time("bdsm_threads");
  std::printf(
      "bdsm_threads: the job path on several cores, report only; %s; %s; the counter's step %.3f us\n",
      s.single ? "float" : "double", cores().text().c_str(), stopwatch().resolution_us());
  if (s.json != nullptr)
    std::fprintf(s.json, "{\"what\":\"machine\",\"cores\":\"%s\",\"precision\":\"%s\",\"load_1m\":%.2f}\n",
                 cores().text().c_str(), s.single ? "float" : "double", load_1m());
  Loads loads(s.single);
  const auto asked = [&s](const char* part) {
    return std::find(s.parts.begin(), s.parts.end(), part) != s.parts.end();
  };
  bool ok = true;  // a part that fails stops none behind it
  if (asked("scaling")) ok = scaling(s, loads) && ok;
  if (asked("worst")) ok = worst(s, loads) && ok;
  if (asked("joins")) ok = (s.single ? joins<float>(s) : joins<double>(s)) && ok;
  if (asked("costs")) ok = (s.single ? costs<float>(s) : costs<double>(s)) && ok;
  if (asked("phases")) ok = (s.single ? phases<float>(s, loads) : phases<double>(s, loads)) && ok;
  for (const int ahead : s.ahead)
    if (asked("board")) ok = board(s, ahead) && ok;
  for (const int ahead : s.ahead)
    if (asked("live")) ok = live(s, ahead) && ok;
  if (asked("full")) ok = full(s) && ok;
  if (s.json != nullptr) std::fclose(s.json);
  return ok ? 0 : 2;
}
