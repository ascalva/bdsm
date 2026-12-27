// -- Bench / bdsm_pools_claims: who takes which unit of a job, and what the choice costs -------------------
// OBJECT:    bdsm_pools_claims, the program behind ADR-0003 5.4's open number on macOS (the P6 plan's P6.7),
//            report-only: a block of the typical piano scene on a live host's thread (live_host.hpp), the
//            units of its jobs given out in three ways (Form), at 2 to 6 participants, and at 1 for the
//            scale; with the board whole and with the board split.
// INVARIANT: it judges no time: it exits 0 after its rounds, 1 for a bad argument, 2 if the system, the pool
//            or a job refused somewhere, or if a way computed other samples than one participant does; what
//            was refused or differed is named and is in no number; every configuration of a round runs once,
//            the three ways in another order from round to round and from count to count; what is measured is
//            in the CSV file as soon as its configuration is done.
// ENFORCED:  test: ctest's bdsm_pools_claims_smoke ("--smoke": a moment of each way); the program's own
//            comparison of the samples, in every run; review: the numbers.
// SEE:       ADR-0003 5.4 (the rule, and the number it lacks), 3.7 (the prototype's) and 7.5; rt/job.hpp
//            (claims, preference maps); junctions/job_plan.hpp (the units, and LPT); gang_phase.inc (the
//            gang's own lines); tests/cpp/t21/builders.hpp (the scene); bdsm_pools_live.cpp (the pool itself,
//            measured); scripts/measure_pools.sh (its run in a measurement night); docs/PROGRESS.md (the
//            numbers).
//
// The question. A sample of the scene is a few phases, one after another, each a table of units: a host row's
// strings, the board whole or a range of its modes or ports. A phase ends when all its units have run, and
// then the next begins. The engine's rule is affinity first: everyone takes its own units, then helps with
// what is left. Is that worth its price?
//
//   affinity   as the engine has it. Every unit has a preferred participant (LPT's: the longest unit first,
//              each to the least loaded so far), who tries its own units first and then any that are left, so
//              a late participant's units are done by others. Before a unit runs it is claimed, with a
//              compare-and-swap on a word of its own; that and the looks at the others' words are the price
//   gang       everyone runs its preferred units and no other, without a claim, and the audio thread waits
//              for everyone. The fastest form of the prototypes, and the one that a single descheduled thread
//              stops. 5.4 names it as a possible fast path; this is the most that one could gain
//   dynamic    nobody has units of its own: whose share a participant takes first is drawn anew for every
//              phase. So a unit's state comes from another core's cache as often as not, or more: what the
//              affinity is worth. (Handing out the units one by one, in order, would cost more again, since a
//              participant then jumps about in strings that are stored row by row.)
//
// On the split board a participant's strings are the same in every phase. With the board whole they are not:
// the plan balances each phase by itself, and the whole board is one long unit of the first, so the phases
// prefer different participants for about half of the strings' work at 2 participants, and for more at more.
// There, affinity itself moves state between the cores, and "dynamic" says less than on the split board.
//
// How the last two are made. The engine has neither. `dynamic` answers the question that the job code asks
// its wait policy before every claim (rt::ClaimAdvice), which exists for the tests: Dealt is the pool's own
// TimedSpin with "not now" for a unit of another's share, until it has looked at every unit once; then it
// takes what is left. Its questions cost about 1% of a sample. `gang` has no claim to ask about, so this
// program is built with a copy of rt/job.hpp that has gang_phase.inc in it, a few lines which no policy but
// Gang wakes (CMakeLists.txt here). A gang cannot begin without a worker, so its block waits for all of them
// before the first job, and that wait is in its time, as it would be in an engine's; a block that a worker
// sits out (it must rest now and then) is given up and begun again, and counted.
//
// How to read a number. "A sample" is a block's time on the host's thread, over its samples: so the wake and
// the workers' arrival are in it, as they are in a plug-in, and a percentile is one of blocks, not of
// samples. "The caller's core" is that core's speed right after each block, against the fastest one core
// reached before the measurement (live_host.hpp): times taken at different speeds cannot be compared.
// "Workers in another cluster" says how many of their blocks began in another cluster of cores than the
// caller's, where the same block takes half as long again: chance, and what the highest percentiles depend
// on. A pool keeps the places that the system first gave it, so the rounds, not the blocks, are what the
// statistics are over: many short ones say more than a few long ones. The load that the report gives is
// mostly this program's own, from the configuration before.
//
// The scene is ADR-0003 section 8's typical one: 468 strings, stored row by row, 308 of them with their
// dampers on, on a board of 32 rows and 300 modes; split, the board is 4 ranges of modes and 4 of ports. One
// participant needs more than half as long again as a block lasts, and two about as long: such a host never
// sleeps between two blocks, and LiveHost gives it a pause now and then.
//
// Not here: schedule S2 (P4); the cost of a claim by itself.

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <type_traits>
#include <vector>

#include "bdsm/junctions/cluster.hpp"
#include "bdsm/junctions/job_plan.hpp"
#include "bdsm/rt/denormal.hpp"

#include "live_host.hpp"
#include "report.hpp"
#include "t21/builders.hpp"

namespace {

using bdsm::Status;
using bdsm::t21::BoardSplit;
using bdsmbench::Ask;
using bdsmbench::Block;
using bdsmbench::blocks_in;
using bdsmbench::LiveHost;
using bdsmbench::Moments;
using bdsmbench::Report;
using bdsmbench::Samples;
using bdsmbench::Setup;
using bdsmbench::Where;
using Real = bdsm::sample_t;

// ===========================================================================================================
// The three ways
// ===========================================================================================================

/// Who may take a unit (the overview).
enum class Form { affinity, gang, dynamic };
/// Its name in the report.
constexpr const char* name_of(Form f) {
  return f == Form::affinity ? "affinity" : f == Form::gang ? "gang" : "dynamic";
}

/// `gang`: TimedSpin, and a yes to the lines of gang_phase.inc. As every policy, one per participant and job.
class Gang : public bdsm::pools::TimedSpin {
 public:
  using bdsm::pools::TimedSpin::TimedSpin;
  /// Whether phase `r` is one that this participant has not been through yet.
  bool first_look(bdsm::rt::Ticket r) noexcept BDSM_NONBLOCKING {
    const bool first = r != round_;
    round_ = r;
    return first;
  }

 private:
  bdsm::rt::Ticket round_ = 0;  ///< the last phase it looked at
};

/// Whose share each unit is in, by table, as the running scene's plan has them (ClusterPlan::lpt). Written
/// between runs, read by every participant of one. One scene runs at a time.
struct Shares {
  static constexpr std::size_t kMost = 256;  ///< units of a table, at most
  std::array<std::array<std::uint8_t, kMost>, bdsm::kJobTables> of{};
  std::uint32_t participants = 1;  ///< among so many
};
Shares shares;

/// `dynamic`: TimedSpin, with an opinion on claims.
class Dealt : public bdsm::pools::TimedSpin {
 public:
  using bdsm::pools::TimedSpin::TimedSpin;

  /// Whether to try the unit that the job code offers: one of the share that this phase has dealt to the
  /// participant, or any that it has passed over once before. A look at a phase offers every unit that nobody
  /// has claimed, and those of the participant's preferred share twice.
  [[nodiscard]] bdsm::rt::ClaimAdvice before_claim(const bdsm::rt::SwitchPoint& at) noexcept
      BDSM_NONBLOCKING {
    using bdsm::rt::ClaimAdvice;
    if (at.what != bdsm::rt::Switch::claim_unit || at.unit < 0) return ClaimAdvice::claim;
    if (at.ticket != phase_) {
      phase_ = at.ticket;
      shift_ = static_cast<std::uint32_t>(mixed(at.ticket) % shares.participants);
    }
    const auto table = static_cast<std::size_t>(
        bdsm::job_table(static_cast<bdsm::JobPhase>(bdsm::rt::ticket_kind(at.ticket))));
    const auto unit = static_cast<std::size_t>(at.unit);
    const auto me = static_cast<std::uint32_t>(at.participant);
    const std::uint32_t preferred = shares.of[table][unit];
    if ((preferred + shift_) % shares.participants == me) return ClaimAdvice::claim;
    return offered_before(unit, preferred == me ? 2 : 1) ? ClaimAdvice::claim : ClaimAdvice::skip;
  }

 private:
  /// `ticket`'s bits, mixed (splitmix64's last step): successive tickets differ by a constant.
  static std::uint64_t mixed(std::uint64_t ticket) noexcept BDSM_NONBLOCKING {
    ticket = (ticket ^ (ticket >> 30)) * 0xBF58476D1CE4E5B9U;
    ticket = (ticket ^ (ticket >> 27)) * 0x94D049BB133111EBU;
    return ticket ^ (ticket >> 31);
  }
  /// This unit has been offered `times` times in this phase already, as often as one look offers it. Counts
  /// this one.
  bool offered_before(std::size_t unit, std::uint32_t times) noexcept BDSM_NONBLOCKING {
    const std::uint32_t phase = bdsm::rt::ticket_instance(phase_) << 2;
    std::uint32_t& s = offers_[unit];
    if ((s & ~3U) != phase) s = phase;
    if ((s & 3U) >= times) return true;
    ++s;
    return false;
  }

  bdsm::rt::Ticket phase_ = 0;                         ///< the phase being looked at
  std::uint32_t shift_ = 0;                            ///< share s is dealt to participant (s + shift) % P
  std::array<std::uint32_t, Shares::kMost> offers_{};  ///< phase << 2 | offers in it, by unit
};

/// The policy of a form: `affinity` is the plug-in's own, untouched.
template <Form form>
using WaitOf = std::conditional_t<form == Form::affinity, bdsm::pools::TimedSpin,
                                  std::conditional_t<form == Form::gang, Gang, Dealt>>;

// ===========================================================================================================
// The scene
// ===========================================================================================================

/// The typical piano scene as a block's work (live_host.hpp): every block loud, at any count.
class Typical {
 public:
  /// The scene with its board split so, its cluster bound to the pool; `per_us`: Load::calibrate()'s.
  template <class Pool>
  Status prepare(Pool& pool, const Setup& /*setup*/, double per_us, const BoardSplit& split) {
    const int p = pool.max_participants();
    per_us_ = per_us;
    scene_ = std::make_unique<bdsm::t21::DampedStrings<Real>>(bdsm::t21::piano_strings(true), 32, true, 0.0,
                                                              bdsm::t21::StringOrder::by_row, p, split);
    if (!scene_->ok || !scene_->cluster.prepared() || !note_shares(p)) return Status::not_ready;
    return scene_->cluster.template bind_executor<typename Pool::Wait>(pool);
  }

  /// One block: a job per control period; then, in no number, some microseconds of known work, which tell how
  /// fast the caller's core runs.
  template <class Pool>
  bool block(Pool& pool, std::uint64_t id, int n, const Ask& ask, Moments& at) noexcept {
    const bdsm::DenormalGuard guard;
    const std::uint64_t entry = bdsmbench::clock_now();
    if (!begin(pool, id, ask.participants)) return false;
    bool ok = true;
    at.begun = bdsmbench::clock_now();
    for (int done = 0; ok && done < n; done += bdsm::kControlPeriod) {
      ok = scene_->cluster.template run_job<false>(std::min(n - done, bdsm::kControlPeriod),
                                                   ask.participants) == Status::ok;
    }
    at.job_end.store(bdsmbench::clock_now(), std::memory_order_relaxed);
    pool.end_block();
    const std::uint64_t end = bdsmbench::clock_now();
    ticks_ = end - entry;
    x_ = bdsmbench::work(x_, static_cast<int>(kProbeUs * per_us_));
    at.own = std::max<std::uint64_t>(1, bdsmbench::clock_now() - end);
    at.own_us = kProbeUs;
    return ok;
  }
  /// The last block's length, without the known work [us]; and the blocks of a gang given up so far. Both on
  /// the host's thread, or after a run.
  [[nodiscard]] double block_us() const { return bdsmbench::us(ticks_); }
  [[nodiscard]] std::uint64_t given_up() const noexcept { return given_up_; }
  /// The board's velocities, which every string has had a part in: equal bits mean equal samples.
  [[nodiscard]] std::vector<Real> state() const {
    std::vector<Real> out;
    for (int n = 0; n < scene_->board.modes(); ++n) out.push_back(scene_->board.velocity(n));
    return out;
  }

 private:
  static constexpr double kProbeUs = 20.0;  ///< the known work, at full speed: the clock reads 1/24 of a us
  static constexpr double kWaitS = 1e-3;    ///< a gang's wait for its workers before it gives a block up
  static constexpr int kTries = 50;         ///< the blocks it gives up in a row before the program does

  /// begin_block(); for a gang, with every worker of the block in it. False, with no block open, if it was
  /// refused or they never come.
  template <class Pool>
  bool begin(Pool& pool, std::uint64_t id, int participants) noexcept {
    if constexpr (std::is_same_v<typename Pool::Wait, Gang>) {
      for (int k = 0; k < kTries; ++k) {
        for (int w = 1; w < participants; ++w)
          joins_[static_cast<std::size_t>(w)] = pool.worker_counts(w).joins;
        if (pool.begin_block(id, participants) != Status::ok) return false;
        if (all_in(pool, participants)) return true;
        pool.end_block();
        ++given_up_;
      }
      return false;
    } else {
      return pool.begin_block(id, participants) == Status::ok;
    }
  }
  /// Every worker below `participants` has joined the open block, within kWaitS.
  template <class Pool>
  bool all_in(const Pool& pool, int participants) noexcept {
    const std::uint64_t from = bdsmbench::clock_now();
    for (int w = 1; w < participants; ++w) {
      while (pool.worker_counts(w).joins == joins_[static_cast<std::size_t>(w)]) {
        if (bdsmbench::clock_now() - from > wait_) return false;
        bdsm::rt::cpu_relax();
      }
    }
    return true;
  }

  /// The plan's shares among p participants, for Dealt: a copy of the plan works them out as prepare() did.
  /// False if a table has more units than there is room for.
  bool note_shares(int p) {
    bdsm::ClusterPlan plan = scene_->cluster.job_plan();
    shares.participants = static_cast<std::uint32_t>(p);
    for (int t = 0; t < bdsm::kJobTables; ++t) {
      const auto table = static_cast<bdsm::JobTable>(t);
      if (plan.table_units(table) > static_cast<int>(Shares::kMost)) return false;
      plan.lpt(table, p);
      const auto starts = plan.starts(p);
      for (std::size_t q = 0; q < static_cast<std::size_t>(p); ++q) {
        for (std::uint32_t i = starts[q]; i < starts[q + 1]; ++i)
          shares.of[static_cast<std::size_t>(t)][plan.order()[i]] = static_cast<std::uint8_t>(q);
      }
    }
    return true;
  }

  double per_us_ = 1.0;                                    ///< multiply-adds per us at full speed
  double x_ = 0.5;                                         ///< the known work's value
  std::uint64_t ticks_ = 0;                                ///< block_us(), in ticks
  const std::uint64_t wait_ = bdsmbench::ticks(kWaitS);    ///< kWaitS, likewise
  std::uint64_t given_up_ = 0;                             ///< given_up()
  std::array<std::uint64_t, 16> joins_{};                  ///< a gang's: each worker's blocks before this one
  std::unique_ptr<bdsm::t21::DampedStrings<Real>> scene_;  ///< the strings, the board and their cluster
};

// ===========================================================================================================
// The runs
// ===========================================================================================================

/// The command line.
struct Options {
  int rounds = 12;                               ///< interleaved rounds
  double seconds = 6.0;                          ///< per configuration and round
  int samples = 128;                             ///< a block's length
  std::vector<int> participants{2, 3, 4, 5, 6};  ///< the counts (fits())
  std::vector<int> split{1, 4};                  ///< the board in so many ranges of modes and of ports
  const char* csv = nullptr;                     ///< every round's values to this file; null: none
};

/// One configuration.
struct Config {
  Form form = Form::affinity;
  int participants = 1;
  int split = 1;  ///< the board's ranges of modes, and of ports; 1: whole
  /// Its name in the report.
  [[nodiscard]] std::string name() const {
    std::string s =
        std::string(split == 1 ? "board whole" : "board split") + ", P = " + std::to_string(participants);
    if (participants > 1) s = s + ", " + name_of(form);
    return s;
  }
};

/// How long a configuration plays before it counts [s].
constexpr double kSettleS = 1.0;

/// One configuration for `seconds`: its values into the report. `alone`: the board's state after as many
/// blocks of one participant; empty: this is that run, and fills it. False, with the reason on stderr and no
/// value in the report, if something was refused or the state is another.
template <Form form>
bool measure(const Config& c, const Options& o, double per_us, Report& report, std::vector<Real>& alone) {
  const std::string name = c.name();
  const auto refuse = [&name](const char* why) {
    std::fprintf(stderr, "bdsm_pools_claims: %s: %s\n", name.c_str(), why);
    return false;
  };
  report.begin();
  const int p = c.participants;
  LiveHost<Typical, WaitOf<form>> host(Setup{o.samples, p - 1, Where::own, true}, per_us,
                                       BoardSplit{c.split, c.split});
  const std::uint64_t n = blocks_in(o.seconds, o.samples);
  Samples sample(n);
  Samples speed(n);
  std::uint64_t joined = 0;
  std::uint64_t given_up = 0;
  const auto on_block = [&](std::uint64_t b, const Block& x) {
    if (b == 0) given_up = host.work().given_up();
    sample.add(host.work().block_us() / o.samples);
    speed.add(100.0 * x.speed);
    joined += static_cast<std::uint64_t>(x.stats.joined);
  };
  if (!host.run(n, [p](std::uint64_t) { return Ask{p}; }, on_block, std::min(kSettleS, o.seconds)))
    return refuse("the system, the pool or a job refused");
  const std::vector<Real> end = host.work().state();
  if (alone.empty()) alone = end;
  if (end != alone) return refuse("other samples than one participant's");

  sample.sort();
  speed.sort();
  const bdsmbench::Span& used = host.span();
  const bdsmbench::Placement::Counts at = host.placement().counts();
  const auto percent = [](std::uint64_t part, double of) {
    return of == 0.0 ? 0.0 : 100.0 * static_cast<double>(part) / of;
  };
  report.add(name, "a sample, median [us]", sample.at(0.5));
  report.add(name, "a sample, least [us]", sample.at(0.0));
  report.add(name, "a sample, p99 of the blocks [us]", sample.at(0.99));
  report.add(name, "a sample, largest of the blocks [us]", sample.at(1.0));
  report.add(name, "a block, median [% of its period]", 100.0 * sample.at(0.5) * 1e-6 * bdsmbench::kRateHz);
  report.add(name, "the caller's core, median [% of full speed]", speed.at(0.5));
  report.add(name, "processor time [cores]", (used.host_cpu_s + used.workers_cpu_s) / used.seconds);
  if (p > 1) {
    report.add(name, "workers that joined [%]", percent(joined, static_cast<double>(n) * (p - 1)));
    report.add(name, "workers on E cores [%]", percent(at.efficiency, static_cast<double>(at.blocks)));
    report.add(name, "workers in another cluster [%]", percent(at.apart, static_cast<double>(at.blocks)));
    report.add(name, "workers in their place", host.in_place());
  }
  if (form == Form::gang)
    report.add(name, "blocks begun again", static_cast<double>(host.work().given_up() - given_up));
  return report.save() || refuse("the file cannot be written");
}

/// For each board one participant, then every count in the three ways, `rounds` times. 0, or 2 if something
/// was refused or a way computed other samples; the rest is measured all the same.
int run(const Options& o, double per_us) {
  Report report(o.csv);
  int status = 0;
  for (int r = 0; r < o.rounds; ++r) {
    report.begin_round();
    for (const int split : o.split) {
      std::vector<Real> alone;
      if (!measure<Form::affinity>(Config{Form::affinity, 1, split}, o, per_us, report, alone)) {
        status = 2;
        continue;  // nothing to hold the others against
      }
      for (const int p : o.participants) {
        if (!bdsmbench::fits(p - 1)) continue;
        for (int k = 0; k < 3; ++k) {
          // From count to count the other way round, so that no way always follows the same one.
          const auto form = static_cast<Form>((r + (p % 2 == 0 ? k : 2 * k)) % 3);
          const Config c{form, p, split};
          const bool ok = form == Form::affinity ? measure<Form::affinity>(c, o, per_us, report, alone)
                          : form == Form::gang   ? measure<Form::gang>(c, o, per_us, report, alone)
                                                 : measure<Form::dynamic>(c, o, per_us, report, alone);
          if (!ok) status = 2;
        }
      }
    }
    std::printf("round %d of %d done, load %.2f\n", r + 1, o.rounds, bdsmbench::load_now());
    std::fflush(stdout);
  }
  report.print();
  return status;
}

/// The options from the command line; false for a bad argument.
bool parse(int argc, char** argv, Options& o) {
  for (int i = 1; i + 1 < argc; i += 2) {
    const std::string key = argv[i];
    const char* const value = argv[i + 1];
    if (key == "--rounds") {
      o.rounds = std::atoi(value);
    } else if (key == "--seconds") {
      o.seconds = std::atof(value);
    } else if (key == "--samples") {
      o.samples = std::atoi(value);
    } else if (key == "--participants") {
      o.participants = bdsmbench::numbers(value);
    } else if (key == "--split") {
      o.split = bdsmbench::numbers(value);
    } else if (key == "--csv") {
      o.csv = value;
    } else {
      return false;
    }
  }
  const auto within = [](const std::vector<int>& v, int least, int most) {
    return !v.empty() && std::all_of(v.begin(), v.end(), [=](int x) { return x >= least && x <= most; });
  };
  return argc % 2 == 1 && o.rounds >= 1 && o.rounds <= 1000 && o.seconds > 0.0 && o.seconds <= 86400.0 &&
         o.samples >= bdsm::kControlPeriod && o.samples <= 8192 && o.samples % bdsm::kControlPeriod == 0 &&
         within(o.participants, 2, 8) && within(o.split, 1, 8);
}

}  // namespace

int main(int argc, char** argv) {
  Options o;
  if (argc == 2 && std::strcmp(argv[1], "--smoke") == 0) {
    o.rounds = 1;
    o.seconds = 0.2;
    o.participants = {2};
  } else if (!parse(argc, argv, o)) {
    std::fprintf(
        stderr,
        "usage: bdsm_pools_claims [--rounds N] [--seconds S] [--samples N] [--participants P,P,...]\n"
        "                       [--split N,N,...] [--csv FILE]\n"
        "       bdsm_pools_claims --smoke\n");
    return 1;
  }
  bdsmtest::one_program_at_a_time("bdsm_pools_claims");
  const double per_us = bdsmbench::Load::calibrate();
  std::printf(
      "bdsm_pools_claims: report-only; the typical scene, %d samples a block, efficiency cores 0-%d,\n"
      "%.0f multiply-adds per us at full speed\n",
      o.samples, bdsmbench::efficiency_cores() - 1, per_us);
  return run(o, per_us);
}
