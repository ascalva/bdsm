// The cluster's job path (core/include/bdsm/junctions/cluster_job.hpp: schedule S1's driver and row
// units, a split board's range units, the strings form and a split string's units, the inputs staged for a
// job's samples, the hooks; ADR-0003 2.1, 4.3, 4.8, 5.2, 15.4; the P3 plan, P3.3 to P3.5), Leg A's smoke test
// at a few participant counts. The full matrix
// (every T21 scene at P = 1-8, both precisions, flush-to-zero, every segmentation) is the check's,
// tests/cpp/t21; this file shows the job path's identity on seven scenes built to reach every piece and
// stage, and its API.
// - Identity (Level 0: bit for bit, signed zeros included). Twins in lockstep: a reference stepped
//   serially (step<Audit>(), each sample's known efforts through the per-step calls before its step)
//   and a candidate in jobs (run_job<Audit>, the same efforts staged in its input log), jobs of random
//   length (never across a tick or an event), cap and Audit. After every job both are recorded with
//   T21's records (tests/cpp/t21/records.hpp: every bank's modes and flows, every string, the
//   per-sample vectors R0H_, rhs_h_, delta0_, delta_, ge_, phi_, f_start_, f_end_, e_S_, the
//   junctions', the contacts', the groups' snapshots, the audit) and compared on bit patterns; a job
//   of one sample compares that sample. Scenes:
//   - PlanScene (cluster_job_fixture.hpp): two hosts whose rows hold run pieces of one and of two
//     strings, per-bank strings and rows with a junction's port alone, strings on no row, a hammer in
//     contact with three strings, a rigid junction and two spring-dampers, one on a row that carries
//     strings (the board's port 0: the solve's effort there, e_S, scattered onto the row before its
//     strings' reactions chain onto it), the three meeting on the plate's one port through three
//     solver ports (their efforts summed into it in port order); with dashpots on five strings (two
//     runs take the dashpot path), switched at control ticks through the commit hook inside the jobs,
//     and the hammer struck again; efforts on every bank and string row. And the same with its board
//     (12 modes, 6 ports) split into mode and port ranges (Cluster::set_bank_ranges; ADR-0003 4.3's
//     L0): R1's mode ranges and R1b's port ranges, the driver's part of the apply, B4a and B4b. And the
//     same with rows in the strings form (Cluster::set_string_units, set_string_ranges; 15.4): a unit per
//     string of the row for each of its passes (R1, R4s), the row's two folds between them (R1c, R3), strings
//     split into mode and port ranges among them, run strings, per-bank ones and strings on no row.
//   - BoardPair (cluster_job_fixture.hpp): two boards split at once, neither of them bank 0, so that a
//     range unit that took the wrong bank would show.
//   - Strings of one to six bank ports (KernelsTwin), in a run and per bank on each storage, on a row and on
//     none: every fused kernel's range form and the generic path's, T21's scenes having neither one port nor
//     four stepped per bank.
//   - A board with a string on each of its ports (BoardTwin), one string so light that a change of its
//     impedance at a tick inside a job renumbers the board's host rows; and its strings made again with one
//     interior port fewer between two jobs, a known effort left on the port that goes.
//   - A KeyChord's cluster with one host-rate and two sub-stepped keys (A6's groups: their begin and
//     commit as units, G0 and G6, and a pass's runs as units when both run, on the driver when one
//     does), struck and struck again, efforts on its rows and on the sub-stepped keys' fast clusters
//     (staged through the host). And the same chord with the host-rate key's one contact failing its
//     solve (a Newton failure: the host's scalar solve capped at one iteration,
//     Cluster::set_scalar_iteration_limit) in samples where the groups' passes solve the host again:
//     the failure count those passes and the groups' commit start from is the one the job keeps for
//     them (job_solve's). And the same with both groups' contacts missing theirs too: a sample's failed
//     groups book one Newton failure together, and none beside the host's own (job_fold_groups). The
//     host-rate hammer sleeps as it flies free: the tick's discarded energy comes after the groups' books.
//     These chords' strings carry no added partial (StringKeySpec::added_partial): their touches are solved
//     together with the bridge, and only so do groups run several times; the first is stepped with it too.
//   - Eight keys on one bridge segment (CapTwin), six of them sub-stepped, thrown again or let go at
//     random every seventh sample, so that groups start at a host solve and, in float, still miss at the
//     last solve a sample may take: the job knows which solve is the last (job_judge).
//   - Six sub-stepped keys on one segment (LateTwin), four of them at rest at compressions found by
//     bisection, so that in some samples groups are first found closable at the P_max-th host solve, and at
//     the solve after it: they run there, and the host is solved a fifth and a sixth time (ADR-0002 6.10's
//     exception), a pass's runs in the fourth phase of runs and, past kJobRunPhases, on the driver. In
//     float also with its other two keys thrown and let go at random, one of them still missing at the
//     P_max-th solve with runs to spare: at the solve after it, it must not run again either.
//   Executors: the serial executor with SerialSync and with SpinWait, one of 8 whose workers never
//   come (participant 0 claims every unit, in each cap's preferred order), and, in the tsan label, the
//   test pool's threads at P = 2 .. 8 (4 under ThreadSanitizer, as test_pool.hpp's max_spin_p says)
//   with the hooked spin policy and every seeded control (late, absent and delayed workers, a perturbed
//   claim order, the straggler).
// - The input log (the API tier): each refusal as documented, staging nothing; a job refused for an
//   input beyond its samples, the log kept; several efforts on one row in one sample, -0.0 and NaN
//   land as the per-step calls land them; an effort whose row, the host's own or a fast cluster's, is gone
//   by its sample, or whose group is, is dropped.
// - The hooks' places: at_sample_begin before the sample's host update and clock (the energy, the
//   clock and the sleep tick's count the reference shows before step()), after_tail and at_sample_end
//   after the sleep tick (those after step()), at every sample; calls from a hook into run_job or the
//   log refused. (That they come after the sub-stepped keys' commit is T21's Leg A's to show.)
// - The trailing output unit (ADR-0003 4.9; bdsm::TrailingJobHooks): an output path in small run behind the
//   driver, one participant per job, in sample order, on what the hooks captured, with the serial loop's
//   bits; after_job on the caller once the job's last trail has run; no hang when no worker comes or
//   when every worker comes after the caller has left.
// - The unprepared cluster: a host update that fails at a tick inside a job leaves the cluster
//   unprepared, and the job then does at each sample what step() does (the clock, the inputs into
//   their rows, a zeroed audit) with the hooks around it, as its serial twin; prepared again, the
//   twins go on alike.
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <limits>
#include <memory>
#include <optional>
#include <random>
#include <span>
#include <string>
#include <thread>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>

#include "bdsm/assemblies/bridge_key.hpp"
#include "bdsm/assemblies/key_chord.hpp"
#include "bdsm/assemblies/piano_tables.hpp"
#include "bdsm/config.hpp"
#include "bdsm/junctions/cluster.hpp"
#include "bdsm/junctions/job_plan.hpp"
#include "bdsm/pools/escape.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/rt/denormal.hpp"
#include "bdsm/rt/executor.hpp"
#include "bdsm/rt/job.hpp"
#include "bdsm/rt/sync.hpp"

#include "cluster_job_fixture.hpp"
#include "job_fixture.hpp"
#include "spruce_fixture.hpp"
#include "t21/records.hpp"
#include "test_pool.hpp"
#include "watchdog.hpp"

namespace {

using bdsm::ClusterTestAccess;
using bdsm::rt::SerialExecutor;
using bdsm::rt::SerialSync;
using bdsm::rt::SpinWait;
using bdsmtest::job::LoneExecutor;
using bdsmtest::plan::PlanScene;
using bdsmtest::plan::StringForm;

// ---------------------------------------------------------------------------------------------------
// Jobs, efforts and records
// ---------------------------------------------------------------------------------------------------

/// One job of n samples on executor ex, in a block of its own (cap participants).
template <class T>
bdsm::Status one_job(bdsm::rt::Executor& ex, bdsm::Cluster<T>& c, int n, int cap, bool audit) {
  static std::uint64_t block = 0;
  REQUIRE(ex.begin_block(++block, cap <= ex.max_participants() ? cap : 1) == bdsm::Status::ok);
  const bdsm::Status st = audit ? c.template run_job<true>(n, cap) : c.template run_job<false>(n, cap);
  ex.end_block();
  return st;
}

/// Samples left before the cluster's next control tick.
template <class T>
int left_in_tick(const bdsm::Cluster<T>& c) {
  const auto t = static_cast<std::uint64_t>(c.sample_time());
  return bdsm::kControlPeriod - static_cast<int>(t % bdsm::kControlPeriod);
}

/// A known effort of one sample: on a row of the host (a bank's port, a string's interior port) or of
/// a sub-stepped group's fast cluster (group >= 0), value [N].
struct Effort {
  std::int64_t sample = 0;
  bdsm::JobInputTarget target = bdsm::JobInputTarget::bank;
  int group = -1;
  int index = 0;
  int port = 0;
  double value = 0.0;
};

/// The rows an effort may land on: the cluster's banks' ports and its strings' interior ports (the
/// host's), and per group its fast cluster's (cluster_of(g)).
struct Rows {
  std::vector<int> bank_ports;                                       ///< per bank, its ports
  std::vector<int> string_ports;                                     ///< per string, its interior ports
  std::vector<std::vector<int>> fast_bank_ports, fast_string_ports;  ///< per group
};

template <class T>
void rows_of(const bdsm::Cluster<T>& c, std::vector<int>& banks, std::vector<int>& strings) {
  banks.clear();
  strings.clear();
  for (int b = 0; b < ClusterTestAccess::banks(c); ++b)
    banks.push_back(ClusterTestAccess::bank(c, b)->ports());
  for (int s = 0; s < ClusterTestAccess::strings(c); ++s)
    strings.push_back(ClusterTestAccess::string(c, s)->interior_ports());
}

/// The reference's per-step call for effort e, before the step of its sample.
template <class T, class Fast>
void apply_effort(bdsm::Cluster<T>& host, Fast&& fast, const Effort& e) {
  switch (e.target) {
    case bdsm::JobInputTarget::bank:
      host.external_bank_effort(e.index, e.port, e.value);
      break;
    case bdsm::JobInputTarget::string:
      host.external_string_effort(e.index, e.port, e.value);
      break;
    case bdsm::JobInputTarget::fast_bank:
      fast(e.group).external_bank_effort(e.index, e.port, e.value);
      break;
    case bdsm::JobInputTarget::fast_string:
      fast(e.group).external_string_effort(e.index, e.port, e.value);
      break;
  }
}

/// The candidate's staging of effort e for the job's sample `offset`.
template <class T>
bdsm::Status stage_effort(bdsm::Cluster<T>& host, const Effort& e, int offset) {
  switch (e.target) {
    case bdsm::JobInputTarget::bank:
      return host.stage_bank_effort(offset, e.index, e.port, e.value);
    case bdsm::JobInputTarget::string:
      return host.stage_string_effort(offset, e.index, e.port, e.value);
    case bdsm::JobInputTarget::fast_bank:
      return host.stage_fast_bank_effort(e.group, offset, e.index, e.port, e.value);
    case bdsm::JobInputTarget::fast_string:
      return host.stage_fast_string_effort(e.group, offset, e.index, e.port, e.value);
  }
  return bdsm::Status::invalid_argument;
}

/// The efforts of sample k: none mostly; else one to three on random rows, a second effort on the same
/// row now and then (their order is the sum's), values in +-0.05 N with -0.0 among them.
inline void draw_efforts(std::mt19937_64& rng, std::int64_t k, double rate, const Rows& r,
                         std::vector<Effort>& out) {
  const auto below = [&rng](std::size_t n) {
    return n == 0 ? std::size_t{0} : static_cast<std::size_t>(rng() % n);
  };
  if (static_cast<double>(rng() >> 11U) * 0x1.0p-53 >= rate) return;
  const int n = 1 + static_cast<int>(rng() % 3U);
  for (int i = 0; i < n; ++i) {
    Effort e;
    e.sample = k;
    const std::size_t groups = r.fast_bank_ports.size();
    const int kind = static_cast<int>(rng() % (groups > 0 ? 4U : 2U));
    e.target = static_cast<bdsm::JobInputTarget>(kind);
    const std::vector<int>* ports = nullptr;
    if (kind >= 2) {
      e.group = static_cast<int>(below(groups));
      ports = kind == 2 ? &r.fast_bank_ports[static_cast<std::size_t>(e.group)]
                        : &r.fast_string_ports[static_cast<std::size_t>(e.group)];
    } else {
      ports = kind == 0 ? &r.bank_ports : &r.string_ports;
    }
    if (ports->empty()) continue;
    e.index = static_cast<int>(below(ports->size()));
    const int np = (*ports)[static_cast<std::size_t>(e.index)];
    if (np < 1) continue;
    e.port = static_cast<int>(below(static_cast<std::size_t>(np)));
    const int v = static_cast<int>(rng() % 21U);
    e.value = v == 0 ? -0.0 : 0.005 * static_cast<double>(v - 10);
    out.push_back(e);
    if ((rng() & 7U) == 0) {  // the same row again: the per-step calls' sum order
      e.value = 0.0031 * static_cast<double>(static_cast<int>(rng() % 9U) - 4);
      out.push_back(e);
    }
  }
}

/// Records of a and b (T21's records: every state and per-sample vector) as of sample k, compared on
/// bit patterns; an empty string when equal, else the first difference named in full.
template <class T>
std::string compare_records(const bdsm::t21::Recorder<T>& ra, const bdsm::t21::Recorder<T>& rb,
                            std::int64_t k, bool audit) {
  std::vector<std::uint64_t> sa(ra.slot_words(), 0);
  std::vector<std::uint64_t> sb(rb.slot_words(), 0);
  ra.fill_begin(sa, k, audit);
  ra.fill_end(sa, k, audit);
  rb.fill_begin(sb, k, audit);
  rb.fill_end(sb, k, audit);
  bdsm::t21::Comparison c;
  bdsm::t21::compare_slot(ra, sa, sb, c);
  if (c.structure_errors > 0) return std::string("records that do not line up: ") + c.structure;
  if (c.differing_words > 0) return bdsm::t21::describe(c.first);
  return {};
}

// ---------------------------------------------------------------------------------------------------
// The scenes
// ---------------------------------------------------------------------------------------------------

/// PlanScene's commit hook (Cluster::set_string_commit_hook): per string, 0 nothing, 1 its dashpot
/// switched (engaged at PlanScene::kDashC, or lifted to c = 0), 2 a boundary that fails the commit
/// (M_bb far below Y_bb / T: Z < 0, test_host_updates_review.cpp's failing hook). commits counts.
template <class T>
struct PlanHook {
  PlanScene<T>* scene = nullptr;
  int mode[16] = {};
  int commits = 0;
  static void commit(void* ctx, int s) noexcept BDSM_NONBLOCKING {
    auto* self = static_cast<PlanHook*>(ctx);
    bdsm::CBString<T>& st = *self->scene->strings.data()[static_cast<std::size_t>(s)];
    const int md = s >= 0 && s < 16 ? self->mode[s] : 0;
    if (md == 1) {
      (void)st.set_dashpot(st.dashpot_engaged() ? 0.0 : PlanScene<T>::kDashC);
    } else if (md == 2) {
      st.set_boundary(1e-9 * st.boundary_mass(), st.boundary_stiffness());
    }
    (void)st.prepare();
    ++self->commits;
  }
};

/// A twin of the PlanScene lockstep: the scene, its hook, its records' parts.
template <class T>
struct PlanTwin {
  PlanScene<T> sc;
  PlanHook<T> hook;
  bdsm::t21::Parts<T> parts;
  int loaded = 0;       ///< jobs that began with the string-row junction carrying a force (coverage)
  int slot_loaded = 0;  ///< jobs that began with all three of the plate's junctions carrying one (coverage)
  /// The scene with participant bound `bound`, its dashpots engaged when asked, its board split into
  /// split_modes x split_ports ranges (PlanScene::set_split; 1 x 1: not split), its strings asked for `forms`
  /// (PlanScene::set_forms).
  void build(int bound, bool dashpots, int split_modes = 1, int split_ports = 1,
             std::vector<StringForm> forms = {}) {
    sc.set_split(split_modes, split_ports);
    sc.set_forms(std::move(forms));
    sc.build(bound, true, 0, dashpots);
    hook.scene = &sc;
    for (const int s : PlanScene<T>::kDashed) hook.mode[s] = 1;
    sc.cl().set_string_commit_hook(&PlanHook<T>::commit, &hook);
    parts.clusters = {&sc.cl()};
    for (const auto& b : sc.banks) parts.banks.push_back(&b->bank);
    for (const auto& s : sc.strings) parts.strings.push_back(s.get());
  }
  bdsm::Cluster<T>& cl() { return sc.cl(); }
  bdsm::Cluster<T>& fast(int) { return sc.cl(); }  // no groups
  /// After each of the reference's steps (lockstep()): nothing to watch here.
  void stepped(bool /*audited*/) {}
  /// The between-job events of sample k: the hammer struck again; a dashpot switched or a string's
  /// impedance moved, committed at the next tick (inside a job); a dashpot engaged or lifted at once,
  /// outside the commit hook, whose terms must then wait for that string's next commit in a job as in
  /// step() (StringSlot::dash_port). Also counts the jobs that start with the string-row junction loaded
  /// (its last force non-zero, so the e_S scattered onto board p0 is), and those that start with all three
  /// of the plate's junctions loaded (so the plate's slot takes the sum of three non-zero efforts, whose
  /// order is the scatter's).
  void events(std::int64_t k) {
    if (cl().junction_force(sc.string_row_junction) != 0.0) ++loaded;
    if (std::all_of(std::begin(sc.plate_junctions), std::end(sc.plate_junctions),
                    [this](int j) { return cl().junction_force(j) != 0.0; }))
      ++slot_loaded;
    if (k == 1100 || k == 2300) sc.strike(k == 1100 ? 3.5 : 1.8);
    if (k % 300 == 7)
      REQUIRE(cl().stage_string_update(PlanScene<T>::kDashed[(k / 300) % 5]) == bdsm::Status::ok);
    if (k % 300 == 107) {
      bdsm::CBString<T>& s = *sc.strings[static_cast<std::size_t>(PlanScene<T>::kDashed[(k / 300 + 2) % 5])];
      if (s.dashpot_port() >= 0)  // a scene built with its dashpots
        REQUIRE(s.set_dashpot(s.dashpot_engaged() ? 0.0 : PlanScene<T>::kDashC) == bdsm::Status::ok);
    }
    if (k % 410 == 5) {
      const int s = static_cast<int>((k / 410) % 13);
      if (s != 1 && s != 4 && s != 8 && s != 9 && s != 11)
        REQUIRE(cl().set_string_impedance(s, sc.strings[static_cast<std::size_t>(s)]->Z() * 1.003) ==
                bdsm::Status::ok);
    }
  }
  [[nodiscard]] static bool event_at(std::int64_t k) {
    return k == 1100 || k == 2300 || k % 300 == 7 || k % 300 == 107 || k % 410 == 5;
  }
};

/// Checks that a plan splits its chord's board into `ranges` (all of them: the stand-in's board has more
/// modes and ports than any asked here), or, at 1 x 1, into none.
inline void check_board_ranges(const bdsm::ClusterPlan& p, const bdsm::BoardRanges& ranges) {
  REQUIRE(p.mode_ranges() == (ranges.whole() ? 0 : ranges.modes));
  REQUIRE(p.port_ranges() == (ranges.whole() ? 0 : ranges.ports));
}

/// Which contact solves of a ChordTwin miss (its overview).
enum class Misses : std::uint8_t {
  none,  ///< none
  host,  ///< the host's: key 84's
  all,   ///< the host's and both groups'
};

/// A twin of the chord lockstep: a KeyChord of three keys on the board stand-in's bridge, MIDI 84 at
/// the host rate, 96 sub-stepped at K = 3 and 103 at K = 2 (two unison strings each), its cluster
/// stepped alone (no catch, no output: the hammers fly on after their rebound).
///
/// With Misses::host, key 84 has one string, so its hammer's contact is the host's only one and takes
/// the scalar solve, and that solve is capped at one iteration (the testing aid
/// Cluster::set_scalar_iteration_limit, not reset by init): it misses while the hammer presses, a
/// Newton failure counted once per sample. step() keeps the count from before its first solve
/// (failures0) for the groups: their passes reset the count to it before each host solve again, and
/// their commit books a group's failure only if the sample booked none. The job keeps that count in
/// job_solve (job_failures0_), so only a sample where the host fails while a group runs shows it.
///
/// With Misses::all, every key has one string and the fast clusters' solves are capped too. A group whose
/// inner solve missed runs again until the solved flow stands still, up to the last pass there is, and
/// its step counts as failed: one Newton failure a sample whichever groups failed, and none more where the
/// host's own solve missed, which the job's fold decides from the groups' books (job_fold_groups).
///
/// Key 84's hammer sleeps at the third tick of a flight in which no effort above 0.2 N reached it (the
/// staged ones stay below), its kinetic energy discarded and booked at that tick, after the groups' books of
/// the same sample: the order of the step's last dissipation sum (ADR-0003 4.3's note, item (d)).
template <class T>
struct ChordTwin {
  std::unique_ptr<bdsm::HeapArena> arena;
  std::unique_ptr<bdsm::KeyChord<T>> chord;
  std::vector<int> group_key;  ///< the key of each sub-stepped group, in group order
  bdsm::t21::Parts<T> parts;
  Misses misses = Misses::none;     ///< the solves that miss (above)
  std::uint64_t failures_seen = 0;  ///< the cluster's Newton failures after the last step (stepped())
  /// Samples of the reference whose host solve failed and was solved again for a group's pass
  /// (substep_last_solves() > 1): the samples where the kept failure count is read (coverage).
  int failed_with_passes = 0;
  int group_failed_alone = 0;      ///< samples in which a group failed and the host's solve held (coverage)
  int group_failed_with_host = 0;  ///< samples in which a group and the host's solve failed (coverage)
  int groups_failed_together = 0;  ///< samples in which both groups failed (coverage)
  bdsm::ModalBank<T>* hammer = nullptr;  ///< key 84's, the cluster's bank 1
  bool was_asleep = false;               ///< it slept after the last step
  int slept_audited = 0;                 ///< audited samples whose tick put it to sleep (coverage)
  /// The chord, its cluster's participant bound `bound`, the solves of `miss` missing (above), its board (81
  /// modes, 32 ports, an element on each) split into `ranges` in its jobs, with `units` key 84's strings
  /// units of them (KeyChordSpec::string_units), and with `added` the added partial on every string.
  void build(int bound, Misses miss = Misses::none, bdsm::BoardRanges ranges = {}, bool units = false,
             bool added = false) {
    misses = miss;
    bdsm::KeyChordSpec cs;
    cs.keys = 3;
    const int notes[3] = {84, 96, 103};
    const int ks[3] = {0, 3, 2};
    for (int k = 0; k < 3; ++k) {
      cs.key[k] = bdsm::default_piano_key(notes[k], cs.fs);
      cs.key[k].unison = miss == Misses::all || (miss == Misses::host && k == 0) ? 1 : 2;
      cs.key[k].substeps = ks[k];
      cs.key[k].added_partial = added;
      if (ks[k] > 0) group_key.push_back(k);
    }
    cs.max_participants = bound;
    cs.board_ranges = ranges;
    cs.string_units = units;
    arena = std::make_unique<bdsm::HeapArena>(bdsm::KeyChord<T>::required_bytes(cs));
    chord = std::make_unique<bdsm::KeyChord<T>>();
    REQUIRE(chord->init(*arena, cs) == bdsm::Status::ok);
    check_board_ranges(chord->cluster().job_plan(), ranges);
    REQUIRE(chord->cluster().job_plan().string_units() == (units ? 2 * cs.key[0].unison : 0));
    if (miss != Misses::none) chord->cluster().set_scalar_iteration_limit(1);
    if (miss == Misses::all)
      for (const int k : group_key) chord->contact_cluster(k).set_scalar_iteration_limit(1);
    hammer = ClusterTestAccess::mutable_bank(chord->cluster(), 1);
    REQUIRE(hammer->modes() == 1);
    REQUIRE(hammer->ports() == 1);
    REQUIRE(hammer->set_sleep(1.0, 0.001) == bdsm::Status::ok);  // 1 J, above any flight's; two ticks' hold
    REQUIRE(hammer->set_quiet_effort(0, 0.2) == bdsm::Status::ok);
    parts.chords = {chord.get()};
  }
  bdsm::Cluster<T>& cl() { return chord->cluster(); }
  bdsm::Cluster<T>& fast(int g) { return chord->contact_cluster(group_key[static_cast<std::size_t>(g)]); }
  /// After each of the reference's steps (lockstep()): counts a sample whose host failed while a
  /// group's pass solved it again, the ways a group's failure met the host's and the other's, and the
  /// audited ticks that put key 84's hammer to sleep. The host's own solve failed when its contact (key
  /// 84's first) did not converge.
  void stepped(bool audited) {
    const std::uint64_t f = cl().newton_failures();
    const bool host = !cl().contact_state(0).converged;
    if (host && f > failures_seen && cl().substep_last_solves() > 1) ++failed_with_passes;
    failures_seen = f;
    int failed = 0;
    for (int g = 0; g < cl().substep_groups(); ++g) failed += cl().substep_group(g).last_failed() ? 1 : 0;
    if (failed > 0) ++(host ? group_failed_with_host : group_failed_alone);
    if (failed > 1) ++groups_failed_together;
    if (audited && hammer->asleep() && !was_asleep) ++slept_audited;
    was_asleep = hammer->asleep();
  }
  /// Every key struck at 0; keys 96 and 103 again at 1500 and 1530, while the others ring. With misses,
  /// key 84 again at 1510 too, so that the host's miss meets key 96's group again.
  void events(std::int64_t k) {
    if (k == 0)
      for (int key = 0; key < 3; ++key) REQUIRE(chord->strike_velocity(key, 90.0 + 10.0 * key));
    if (k == 1500) REQUIRE(chord->strike_velocity(1, 70.0));
    if (k == 1510 && misses != Misses::none) REQUIRE(chord->strike_velocity(0, 110.0));
    if (k == 1530) REQUIRE(chord->strike_velocity(2, 120.0));
  }
  [[nodiscard]] static bool event_at(std::int64_t k) { return k == 0 || k == 1500 || k == 1510 || k == 1530; }
};

/// The random events of the solve cap's lockstep and the late starts': key `key` thrown at 1-61 m/s, or its
/// contacts' compressions set at random (a restrike in contact, a sudden release), by draws u() in [0, 1).
template <class T, class Draw>
void throw_or_release(bdsm::KeyChord<T>& chord, int key, Draw&& u) {
  if (u() < 0.5) {
    REQUIRE(chord.strike(key, 1.0 + 60.0 * u()));
  } else {
    for (int i = 0; i < chord.spec().key[key].unison; ++i)
      chord.contact_cluster(key).set_contact_compression(chord.contact_id(key, i), (u() - 0.7) * 2e-4);
  }
}
/// A draw in [0, 1) from rng.
inline double draw(std::mt19937& rng) { return static_cast<double>(rng() >> 8U) * 0x1.0p-24; }

/// A twin of the solve cap's lockstep: eight keys on segment 14 of the stand-in's bridge, C8, B7, A7, F#7,
/// E7 and C#7 sub-stepped at K = 3, 5, 4, 2, 8 and 2, A6 and G6 at the host rate, their felts' lambda 1 s/m;
/// every seventh sample a random key is thrown or let go (throw_or_release), as test_substep_review.cpp's
/// restrikes_and_releases does with the serial step. So the solved flow departs from the extrapolated one,
/// groups start at a host solve, and in float some still miss at the P_max-th solve with runs to spare: only
/// the job's own count of solves (job_judge's last_solve) then stops their next run. A handful of samples do
/// that, and which ones hangs on the strings and on the last bits, so on the machine too: the keys are those
/// it was found with (spruce_fixture.hpp), and the events' seed is the test's to choose.
template <class T>
struct CapTwin {
  static constexpr std::uint32_t kSeed = 3;  ///< the first draw of the events that a test takes
  std::unique_ptr<bdsm::HeapArena> arena;
  std::unique_ptr<bdsm::KeyChord<T>> chord;
  bdsm::t21::Parts<T> parts;
  std::mt19937 rng;  ///< the events' draws: both twins make the same
  int capped = 0;    ///< samples whose P_max-th solve left a group with runs to spare unaccepted (coverage)
  /// The chord, its cluster's participant bound `bound`, its events drawn from `events_seed`, its board split
  /// into `ranges` in its jobs, and with `units` the host-rate keys' strings units of them, on rows they
  /// share with the sub-stepped keys'.
  void build(int bound, std::uint32_t events_seed, bdsm::BoardRanges ranges = {}, bool units = false) {
    rng.seed(events_seed);
    const int notes[8] = {108, 107, 105, 102, 100, 97, 93, 91};
    const int ks[8] = {3, 5, 4, 2, 8, 2, 0, 0};
    bdsm::KeyChordSpec cs;
    cs.keys = 8;
    for (int k = 0; k < 8; ++k) {
      cs.key[k] = bdsmtest::old_piano_key(notes[k], cs.fs);
      cs.key[k].substeps = ks[k];
      cs.key[k].added_partial = false;
      cs.key[k].hammer.felt_lambda_s_m = 1.0;
      cs.segment[k] = 14;
    }
    cs.max_participants = bound;
    cs.board_ranges = ranges;
    cs.string_units = units;
    arena = std::make_unique<bdsm::HeapArena>(bdsm::KeyChord<T>::required_bytes(cs));
    chord = std::make_unique<bdsm::KeyChord<T>>();
    REQUIRE(chord->init(*arena, cs) == bdsm::Status::ok);
    check_board_ranges(chord->cluster().job_plan(), ranges);
    REQUIRE(chord->cluster().job_plan().string_units() ==
            (units ? 2 * (cs.key[6].unison + cs.key[7].unison) : 0));
    parts.chords = {chord.get()};
  }
  bdsm::Cluster<T>& cl() { return chord->cluster(); }
  bdsm::Cluster<T>& fast(int g) { return chord->contact_cluster(g); }  // keys 0-5 are the groups, in order
  /// After each of the reference's steps (lockstep()): counts the samples the cap decides.
  void stepped(bool /*audited*/) {
    if (cl().substep_last_solves() != bdsm::SubstepGroup<T>::kMaxPasses) return;
    for (int g = 0; g < cl().substep_groups(); ++g) {
      const bdsm::SubstepGroup<T>& x = cl().substep_group(g);
      if (x.last_active() && x.last_failed() && x.last_runs() < bdsm::SubstepGroup<T>::kMaxPasses) {
        ++capped;
        return;
      }
    }
  }
  /// Every seventh sample, a random key thrown or let go.
  void events(std::int64_t k) {
    if (!event_at(k)) return;
    const int key = static_cast<int>(draw(rng) * 8.0) % 8;
    throw_or_release(*chord, key, [this] { return draw(rng); });
  }
  [[nodiscard]] static bool event_at(std::int64_t k) { return k % 7 == 0; }
};

/// One sample of LateTwin's schedule: the late keys' contact compressions [m] before it (-1: far off).
struct LateStart {
  static constexpr int kLate =
      4;  ///< the late keys: 0 and 1 to start at the P_max-th solve, 2 and 3 after it
  std::int64_t sample = 0;
  double d[kLate] = {-1.0, -1.0, -1.0, -1.0};
};

/// A twin of the late starts' lockstep: six sub-stepped keys on segment 14 of the stand-in's bridge. Keys 0
/// and 1 are thrown every 160 samples and run in passes 1 to P_max - 1; keys 2 to 5 rest, one string each,
/// their contacts far off but in the schedule's samples, whose compressions late_starts() finds: there a
/// group's bound first reaches its contact at the P_max-th host solve, or at the solve after that one, so its
/// first run follows it and the host is solved once more. With `wild` (a seed; 0: none), keys 0 and 1 are
/// thrown or let go at random every seventh sample instead, as CapTwin's: so one of them may start at a host
/// solve and, in float, still miss at the P_max-th with a run to spare. Where a late key's start there has
/// the host solved again, and a second one's after that solve once more, the thrown key's must not run again
/// after either, and only the job's count of solves says so. The arena is a SubArena over the twin's own
/// bytes, so that the search can put a step's start back.
template <class T>
struct LateTwin {
  std::vector<std::byte> memory;
  std::unique_ptr<bdsm::SubArena> arena;
  std::unique_ptr<bdsm::KeyChord<T>> chord;
  bdsm::t21::Parts<T> parts;
  std::vector<LateStart> schedule;
  std::uint32_t wild = 0;  ///< the seed of keys 0 and 1's random events; 0: thrown every 160 samples
  std::mt19937 rng;        ///< those events' draws: both twins make the same
  int late = 0;            ///< samples solved more than P_max times (coverage)
  int late_pairs = 0;      ///< those with two groups started at the solve after the P_max-th (coverage)
  int spared = 0;          ///< those in which a thrown key's group missed with runs to spare (coverage)
  int max_solves = 0;      ///< the most host solves of a sample (coverage)
  /// The chord, its cluster's participant bound `bound`, keys 0 and 1's events as `events_seed` says
  /// (`wild`), its board split into `ranges` in its jobs.
  void build(int bound, std::uint32_t events_seed, bdsm::BoardRanges ranges = {}) {
    wild = events_seed;
    rng.seed(events_seed);
    const int notes[6] = {96, 97, 100, 102, 105, 107};
    const int ks[6] = {3, 2, 2, 3, 2, 4};
    bdsm::KeyChordSpec cs;
    cs.keys = 6;
    for (int k = 0; k < 6; ++k) {
      cs.key[k] = bdsm::default_piano_key(notes[k], cs.fs);
      cs.key[k].substeps = ks[k];
      cs.key[k].added_partial = false;
      cs.key[k].unison = k < 2 ? 2 : 1;
      cs.key[k].hammer.felt_lambda_s_m = 1.0;
      cs.segment[k] = 14;
    }
    cs.max_participants = bound;
    cs.board_ranges = ranges;
    memory.resize(bdsm::KeyChord<T>::required_bytes(cs) + bdsm::Arena::kMaxAlign);
    arena = std::make_unique<bdsm::SubArena>(std::span<std::byte>(memory));
    chord = std::make_unique<bdsm::KeyChord<T>>();
    REQUIRE(chord->init(*arena, cs) == bdsm::Status::ok);
    check_board_ranges(chord->cluster().job_plan(), ranges);
    parts.chords = {chord.get()};
    for (int i = 0; i < LateStart::kLate; ++i) rest(i);
  }
  /// Late key i's hammer at rest (1e-12 m/s), its contact far off.
  void rest(int i) {
    REQUIRE(chord->strike(2 + i, 1e-12));
    place(i, -1.0);
  }
  /// Late key i's contact at compression d [m].
  void place(int i, double d) {
    chord->contact_cluster(2 + i).set_contact_compression(chord->contact_id(2 + i, 0), d);
  }
  bdsm::Cluster<T>& cl() { return chord->cluster(); }
  bdsm::Cluster<T>& fast(int g) { return chord->contact_cluster(g); }  // every key is a group, in order
  /// Whether, in the last step, a thrown key's group was left unaccepted with runs to spare.
  [[nodiscard]] bool spares() {
    for (int g = 0; g < 2; ++g) {
      const bdsm::SubstepGroup<T>& x = cl().substep_group(g);
      if (x.last_active() && x.last_failed() && x.last_runs() < bdsm::SubstepGroup<T>::kMaxPasses)
        return true;
    }
    return false;
  }
  /// After each of the reference's steps (lockstep()): counts the samples solved more than P_max times.
  void stepped(bool /*audited*/) {
    const int solves = cl().substep_last_solves();
    max_solves = std::max(max_solves, solves);
    if (solves <= bdsm::SubstepGroup<T>::kMaxPasses) return;
    ++late;
    spared += spares() ? 1 : 0;
    late_pairs += solves > bdsm::SubstepGroup<T>::kMaxPasses + 1 && cl().substep_group(4).last_runs() == 1 &&
                          cl().substep_group(5).last_runs() == 1
                      ? 1
                      : 0;
  }
  /// Whether keys 0 and 1 have an event at sample k.
  [[nodiscard]] bool throw_at(std::int64_t k) const {
    return wild != 0 ? k % 7 == 0 : k % 160 == 0 || k % 160 == 3;
  }
  /// The throws of sample k.
  void throws(std::int64_t k) {
    if (!throw_at(k)) return;
    if (wild != 0) {
      const int key = draw(rng) < 0.5 ? 0 : 1;
      throw_or_release(*chord, key, [this] { return draw(rng); });
    } else if (k % 160 == 0) {
      REQUIRE(chord->strike(0, 20.0 + 9.0 * static_cast<double>(k % 7)));
    } else {
      REQUIRE(chord->strike(1, 35.0 + 7.0 * static_cast<double>(k % 5)));
    }
  }
  /// The throws, the schedule's compressions, and the late keys at rest again the sample after.
  void events(std::int64_t k) {
    throws(k);
    for (const LateStart& e : schedule)
      for (int i = 0; i < LateStart::kLate; ++i) {
        if (e.sample == k) place(i, e.d[i]);
        if (e.sample + 1 == k) rest(i);
      }
  }
  /// A throw, a scheduled sample (a job of its own: its phases are then its job's last sample's) or the one
  /// after it.
  [[nodiscard]] bool event_at(std::int64_t k) const {
    return throw_at(k) || std::any_of(schedule.begin(), schedule.end(),
                                      [k](const LateStart& e) { return k == e.sample || k == e.sample + 1; });
  }
};

/// LateTwin's schedule over its first `samples` samples, at most `want` entries, found on a serial twin. At a
/// sample whose passes take P_max host solves with the late keys far off, bisection on the doubles gives the
/// compression below which late key i stays idle; just above it the key starts at the solve whose flow
/// brings its bound highest. Where that is the P_max-th solve, the largest compression that still starts it
/// there is kept (the run then has the most force to give the host), for late keys 0 and 1; then the same
/// for late keys 2 and 3 at the solve that follows their runs. With `wild` (LateTwin's), only the samples
/// where a thrown key's group misses at the P_max-th solve with runs to spare and still does after two more:
/// one late key started there, another at the solve that follows its run. The search runs again on every
/// toolchain, since the compressions depend on the last bits of the flows.
template <class T>
std::vector<LateStart> late_starts(std::int64_t samples, std::size_t want, std::uint32_t wild) {
  using Chord = bdsm::KeyChord<T>;
  constexpr int kPmax = bdsm::SubstepGroup<T>::kMaxPasses;
  LateTwin<T> s;
  s.build(1, wild);
  std::vector<std::byte> bytes(s.memory.size());
  std::vector<std::byte> object(sizeof(Chord));
  std::vector<LateStart> found;
  for (std::int64_t k = 0; k < samples && found.size() < want; ++k) {
    s.events(k);
    std::memcpy(bytes.data(), s.memory.data(), bytes.size());
    std::memcpy(object.data(), static_cast<const void*>(s.chord.get()), object.size());
    LateStart e;
    e.sample = k;
    // The step from the kept start with the late keys at e.d: its host solves.
    const auto trial = [&] {
      std::memcpy(s.memory.data(), bytes.data(), bytes.size());
      std::memcpy(static_cast<void*>(s.chord.get()), object.data(), object.size());
      for (int i = 0; i < LateStart::kLate; ++i)
        if (e.d[i] != -1.0) s.place(i, e.d[i]);
      s.cl().template step<false>();
      return s.cl().substep_last_solves();
    };
    const auto starts_at = [&](int i, int solve) {
      return trial() == solve + 1 && s.chord->group(2 + i).last_runs() == 1;
    };
    // Between in (a compression that `keep` holds for) and out (one it fails for), the doubles' boundary.
    const auto boundary = [](double in, double out, auto&& keep) {
      for (double mid = in + 0.5 * (out - in); mid != in && mid != out; mid = in + 0.5 * (out - in))
        (keep(mid) ? in : out) = mid;
      return std::pair<double, double>(in, out);
    };
    const auto tune = [&](int i, int solve) {
      const double start = boundary(-0.1, -1e-30, [&](double d) {
                             e.d[i] = d;
                             (void)trial();
                             return !s.chord->group(2 + i).last_active();
                           }).second;
      e.d[i] = start;
      if (!starts_at(i, solve)) return e.d[i] = -1.0, false;
      e.d[i] = boundary(start, -1e-30, [&](double d) {
                 e.d[i] = d;
                 return starts_at(i, solve);
               }).first;
      return true;
    };
    if (wild != 0 && k > 20 && trial() == kPmax && s.spares()) {
      // Late key i started at this solve, a thrown key's group still left with runs to spare after the next.
      const auto starts_beside_a_miss = [&](int i, int solve) {
        if (tune(i, solve) && trial() == solve + 1 && s.spares()) return true;
        return e.d[i] = -1.0, false;
      };
      bool both = false;
      for (int i = 0; i < LateStart::kLate && !both; ++i) {
        if (!starts_beside_a_miss(i, kPmax)) continue;
        for (int j = 0; j < LateStart::kLate && !both; ++j)
          both = j != i && starts_beside_a_miss(j, kPmax + 1);
        if (!both) e.d[i] = -1.0;
      }
      if (both) found.push_back(e);
    } else if (wild == 0 && k > 20 && trial() == kPmax) {
      // Two keys at each solve, each tuned with the other far off.
      const auto tune_pair = [&](int i, int solve) {
        (void)tune(i, solve);
        const double d = e.d[i];
        e.d[i] = -1.0;
        const bool second = tune(i + 1, solve);
        e.d[i] = d;
        return second || d != -1.0;
      };
      if (tune_pair(0, kPmax) && trial() == kPmax + 1) {
        (void)tune_pair(2, kPmax + 1);
        found.push_back(e);
      }
    }
    if (found.empty() || found.back().sample != k) std::fill(std::begin(e.d), std::end(e.d), -1.0);
    s.schedule = found;
    (void)trial();
  }
  return found;
}

/// A twin of the two boards' lockstep: BoardPair, its hammer struck again while the boards ring.
template <class T>
struct PairTwin {
  bdsmtest::plan::BoardPair<T> sc;
  bdsm::t21::Parts<T> parts;
  int coupled = 0;  ///< jobs that began with the spring between the boards carrying a force (coverage)
  /// The scene with participant bound `bound`, the boards split as asked, `bar` asked of the bar
  /// (BoardPair::build), and the boards' ports (BoardPair::set_ports).
  void build(int bound, std::pair<int, int> a = {1, 1}, std::pair<int, int> b = {1, 1},
             std::pair<int, int> bar = {1, 1}, std::pair<int, int> ports = {5, 7}) {
    sc.set_ports(ports.first, ports.second);
    sc.build(bound, a, b, bar);
    parts.clusters = {&sc.cl()};
    for (const auto& x : sc.banks) parts.banks.push_back(&x->bank);
    for (const auto& x : sc.strings) parts.strings.push_back(x.get());
  }
  bdsm::Cluster<T>& cl() { return sc.cl(); }
  bdsm::Cluster<T>& fast(int) { return sc.cl(); }  // no groups
  /// After each of the reference's steps (lockstep()): nothing to watch here.
  void stepped(bool /*audited*/) {}
  /// The hammer struck again at 700; counts the jobs that start with the boards coupled by a force.
  void events(std::int64_t k) {
    if (cl().junction_force(sc.spring) != 0.0) ++coupled;
    if (k == 700) sc.strike(3.0);
  }
  [[nodiscard]] static bool event_at(std::int64_t k) { return k == 700; }
};

/// A twin of a board (9 modes, 4 ports) with a per-bank string on each port, string s on port s and so on
/// host row s, for a change of the rows between two samples of a job, or of the strings between two jobs.
///
/// The rows (built with `light`). A host's rows stand in the order [Z_H > 0 | Z_H = 0], each part by port
/// (Cluster::build_hosts). String 0's weight is 1e-150, so its row's Z_H = w^2 Z is 1e-300 of its Z, above 0;
/// with Z moved to 1e-30 kg/s the product underflows to 0. The commit of that Z, at a tick, puts its row
/// behind the other three, which move up by one; the commit of its old Z brings it back. The plan keeps the
/// rows of the last prepare() meanwhile.
///
/// The strings (reshape()): each initialized again with another count of interior ports, as a caller may
/// between two prepare()s.
template <class T>
struct BoardTwin {
  static constexpr int kStrings = 4;
  static constexpr double kFs = 48000.0;
  std::unique_ptr<bdsmtest::OwnedBank<T>> board;
  std::vector<std::unique_ptr<bdsm::HeapArena>> arenas;  ///< the strings', one more for each reshape()
  std::vector<std::unique_ptr<bdsm::CBString<T>>> strings;
  std::unique_ptr<bdsmtest::OwnedCluster<T>> oc;
  bdsm::t21::Parts<T> parts;
  bool light = false;  ///< string 0's row changes class at ticks
  double z0 = 0.0;     ///< string 0's Z as prepare() makes it [kg/s]
  int behind = 0;      ///< samples of the reference with string 0's row behind the others (coverage)
  int in_place = 0;    ///< those with it before them (coverage)

  /// The scene with participant bound `bound`, its strings of `interior` interior ports, asked for `forms`.
  void build(int bound, const std::vector<StringForm>& forms, int interior, bool light_row) {
    light = light_row;
    board = std::make_unique<bdsmtest::OwnedBank<T>>(9, kStrings, kFs);
    bdsmtest::plan::fill_bank(board->bank, 70.0, 12.0, 0.3, kFs, 0.29);
    const auto [modes, ports] = bdsmtest::plan::range_room(forms);
    typename bdsm::Cluster<T>::Capacity cap{.banks = 1,
                                            .strings = kStrings,
                                            .ports = 0,
                                            .junctions = 0,
                                            .contacts = 0,
                                            .terms = 0,
                                            .host_ports = kStrings};
    cap.max_participants = bound;
    cap.mode_ranges = modes;
    cap.port_ranges = ports;
    cap.string_units = kStrings;
    oc = std::make_unique<bdsmtest::OwnedCluster<T>>(cap, kFs);
    REQUIRE(cl().add_bank(&board->bank) == 0);
    for (int s = 0; s < kStrings; ++s) strings.push_back(std::make_unique<bdsm::CBString<T>>());
    make_strings(interior);
    for (int s = 0; s < kStrings; ++s)
      REQUIRE(cl().add_string(strings[static_cast<std::size_t>(s)].get(), 0, s,
                              light && s == 0 ? 1e-150 : 1.0 - 0.1 * s) == s);
    bdsmtest::plan::ask_forms(cl(), forms);
    REQUIRE(cl().prepare() == bdsm::Status::ok);
    z0 = strings[0]->Z();
    parts.clusters = {&cl()};
    parts.banks = {&board->bank};
    for (const auto& s : strings) parts.strings.push_back(s.get());
  }
  /// Every string initialized on an arena of its own, with `interior` interior ports: 24 modes, three blocks
  /// of the fused kernels.
  void make_strings(int interior) {
    std::vector<double> at;
    for (int i = 0; i < interior; ++i) at.push_back(0.11 + 0.07 * i);
    for (int s = 0; s < kStrings; ++s) {
      const bdsm::StringPhysics ph = bdsmtest::plan::string_at(110.0 + 30.0 * s, 24);
      REQUIRE(bdsm::string_mode_count(ph, kFs) == 24);
      arenas.push_back(std::make_unique<bdsm::HeapArena>(bdsm::CBString<T>::required_bytes(24, interior)));
      bdsm::CBString<T>& str = *strings[static_cast<std::size_t>(s)];
      REQUIRE(str.init(*arenas.back(), 24, interior, kFs) == bdsm::Status::ok);
      REQUIRE(bdsm::configure_cb_string(str, ph, at) == bdsm::Status::ok);
    }
  }
  /// The strings again, with `interior` interior ports, and the cluster prepared.
  void reshape(int interior) {
    make_strings(interior);
    REQUIRE(cl().prepare() == bdsm::Status::ok);
  }
  bdsm::Cluster<T>& cl() { return oc->cluster; }
  bdsm::Cluster<T>& fast(int) { return cl(); }  // no groups
  /// After each of the reference's steps (lockstep()): the order of its rows.
  void stepped(bool /*audited*/) { ++(cl().string_host_row(1) == 0 ? behind : in_place); }
  /// String 0's Z moved to 1e-30 kg/s, or back, every hundredth sample: committed at the next tick.
  void events(std::int64_t k) {
    if (event_at(k))
      REQUIRE(cl().set_string_impedance(0, (k / 100) % 2 == 0 ? 1e-30 : z0) == bdsm::Status::ok);
  }
  [[nodiscard]] bool event_at(std::int64_t k) const { return light && k % 100 == 20; }
};

/// A twin of a board (12 modes, 6 ports) and five strings of one port count, 1 to 4 bank ports, each fused
/// kernel's storage and place among them: strings 0 and 1 a layout's run on board p0, 2 per bank on p1, 3 per
/// bank on no row, 4 a layout string on no row, a run of its own (3 breaks the order). With more ports than a
/// layout takes (5 and 6), all five are per bank, on the generic path. Built without `runs`
/// (Cluster::set_string_runs(false)), the layout's strings are stepped per bank too, on its blocked columns.
/// A spring-damper to ground on every interior port, or on strings 1 and 2 a dashpot on the last one, puts a
/// solved effort on each of them. Every mode starts with a velocity, so that a string on no row, or with no
/// interior port, moves too. Built with `elements`, the per-bank strings 2 and 3 hold a one-port element each
/// (the bank initialized again with room for one), on port 0, which the modes' motion drives.
template <class T>
struct KernelsTwin {
  static constexpr int kStrings = 5;                     ///< its strings (above)
  static constexpr double kFs = 48000.0;                 ///< [Hz]
  std::unique_ptr<bdsmtest::OwnedBank<T>> board;         ///< the host bank, on its arena
  std::vector<std::unique_ptr<bdsm::HeapArena>> arenas;  ///< the layout's, and the per-bank strings'
  std::unique_ptr<bdsm::StringLayout<T>> layout;         ///< strings 0, 1 and 4's, where it takes their ports
  std::vector<std::unique_ptr<bdsm::CBString<T>>> strings;  ///< the strings, in the cluster's order
  std::unique_ptr<bdsmtest::OwnedCluster<T>> oc;            ///< the cluster, on its arena
  bdsm::t21::Parts<T> parts;                                ///< what lockstep() records of the twin

  /// The scene with participant bound `bound`, its strings of `interior` interior ports, asked for `forms`.
  void build(int bound, const std::vector<StringForm>& forms, int interior, bool runs = true,
             bool elements = false) {
    constexpr int kModes[kStrings] = {21, 13, 19, 11, 16};  // scalar tails on the per-bank ones
    constexpr double kF0[kStrings] = {60.0, 61.0, 70.0, 82.0, 75.0};
    constexpr bool kInLayout[kStrings] = {true, true, false, false, true};
    constexpr bool kDashed[kStrings] = {false, true, true, false, false};
    constexpr int kPort[kStrings] = {0, 0, 1, -1, -1};  // the board's port, -1: no row
    const bool fits = interior + 1 <= bdsm::StringLayout<T>::kMaxPorts;
    board = std::make_unique<bdsmtest::OwnedBank<T>>(12, 6, kFs);
    bdsmtest::plan::fill_bank(board->bank, 55.0, 15.0, 0.4, kFs, 0.0);
    std::vector<double> at;
    for (int i = 0; i < interior; ++i) at.push_back(0.11 + 0.07 * i);
    const typename bdsm::StringLayout<T>::Capacity lc{3, kModes[0] + kModes[1] + kModes[4],
                                                      fits ? interior + 1 : 1};
    arenas.push_back(std::make_unique<bdsm::HeapArena>(bdsm::StringLayout<T>::required_bytes(lc)));
    layout = std::make_unique<bdsm::StringLayout<T>>();
    REQUIRE(layout->init(*arenas.back(), lc) == bdsm::Status::ok);
    for (int i = 0; i < kStrings; ++i) {
      strings.push_back(std::make_unique<bdsm::CBString<T>>());
      bdsm::CBString<T>& s = *strings.back();
      if (kInLayout[i] && fits) {
        REQUIRE(s.init(*layout, kModes[i], interior, kFs) == bdsm::Status::ok);
      } else {
        arenas.push_back(std::make_unique<bdsm::HeapArena>(
            bdsm::CBString<T>::required_bytes(kModes[i], interior) +
            bdsm::ModalBank<T>::required_bytes(kModes[i], interior + 1, 1)));
        REQUIRE(s.init(*arenas.back(), kModes[i], interior, kFs) == bdsm::Status::ok);
        if (elements && !kInLayout[i]) {
          bdsm::ModeCoeffs c;
          REQUIRE(bdsm::design_physical_mode(0.004, 0.4, 3.0e4, kFs, c) == bdsm::Status::ok);
          REQUIRE(s.bank().init(*arenas.back(), kModes[i], interior + 1, kFs, 1) == bdsm::Status::ok);
          REQUIRE(s.bank().set_element(0, 0, c) == bdsm::Status::ok);
        }
      }
      const bdsm::StringPhysics ph = bdsmtest::plan::string_at(kF0[i], kModes[i]);
      REQUIRE(bdsm::string_mode_count(ph, kFs) == kModes[i]);
      REQUIRE(bdsm::configure_cb_string(s, ph, at) == bdsm::Status::ok);
      if (kDashed[i] && interior > 0) {  // then prepare(), then c (CBString's order)
        REQUIRE(s.set_dashpot_port(interior - 1) == bdsm::Status::ok);
        REQUIRE(s.prepare() == bdsm::Status::ok);
        REQUIRE(s.set_dashpot(0.3) == bdsm::Status::ok);
      }
      for (int n = 0; n < kModes[i]; ++n)
        s.bank().set_state(n, 1e-6 * ((n * 7 + i) % 5 - 2), 1e-2 * ((n * 3 + i) % 7 - 3));
    }
    const auto [modes, ports] = bdsmtest::plan::range_room(forms);
    typename bdsm::Cluster<T>::Capacity cap{.banks = 1,
                                            .strings = kStrings,
                                            .ports = kStrings * interior,
                                            .junctions = kStrings * interior,
                                            .contacts = 0,
                                            .terms = kStrings * interior,
                                            .host_ports = 6};
    cap.max_participants = bound;
    cap.mode_ranges = modes;
    cap.port_ranges = ports;
    cap.string_units = kStrings;
    oc = std::make_unique<bdsmtest::OwnedCluster<T>>(cap, kFs);
    REQUIRE(cl().add_bank(&board->bank) == 0);
    for (int i = 0; i < kStrings; ++i)
      REQUIRE(cl().add_string(strings[static_cast<std::size_t>(i)].get(), kPort[i] < 0 ? -1 : 0,
                              std::max(kPort[i], 0), 1.0) == i);
    for (int i = 0; i < kStrings; ++i)
      for (int k = 0; k < (kDashed[i] ? interior - 1 : interior);
           ++k) {  // a dashpot's port is no solver port
        const bdsm::Term row[1] = {{cl().string_port(i, k), 1.0}};
        REQUIRE(cl().add_spring_damper(row, 800.0 * (1 + i + k), 0.1) >= 0);
      }
    bdsmtest::plan::ask_forms(cl(), forms);
    REQUIRE(cl().set_string_runs(runs) == bdsm::Status::ok);
    REQUIRE(cl().prepare() == bdsm::Status::ok);
    parts.clusters = {&cl()};
    parts.banks = {&board->bank};
    for (const auto& s : strings) parts.strings.push_back(s.get());
  }
  /// The cluster.
  bdsm::Cluster<T>& cl() { return oc->cluster; }
  /// A group's fast cluster: it has none, so its own (never asked for).
  bdsm::Cluster<T>& fast(int) { return cl(); }
  /// After each of the reference's steps (lockstep()): nothing to watch here.
  void stepped(bool /*audited*/) {}
  /// No events between jobs.
  void events(std::int64_t /*k*/) {}
  /// None at any sample.
  [[nodiscard]] static bool event_at(std::int64_t /*k*/) { return false; }
};

/// What one lockstep run covered.
struct Covered {
  int jobs = 0;
  int audited = 0;
  std::int64_t samples = 0;          ///< the jobs' samples
  std::int64_t audited_samples = 0;  ///< those of audited jobs
  int efforts = 0;
  int max_cap = 0;
  int one_sample_jobs = 0;
  int run_phase_jobs = 0;  ///< jobs whose last sample opened a phase for the sub-stepped groups' runs
  std::int64_t run_phases_seen = 0;  ///< the phases of runs those last samples opened
  std::int64_t begin_phases = 0;     ///< samples at which two groups or more had a begin to make
  int most_phases = 0;               ///< the most phases one of those last samples opened (phases_opened)
};

/// The phases the last sample of c's last job opened, by the plan and the driver's own count of the runs'
/// (cluster_job.hpp's table): R1, R3 and R5; R1b with a split board or string; R1c and R4s with a row in the
/// strings form; in a plain job B4a and B4b with a split board; G6 with two groups or more, and G0 where two
/// of them had a begin to make; the runs'.
template <class T>
int phases_opened(const bdsm::Cluster<T>& c, bool audited) {
  const bdsm::ClusterPlan& p = c.job_plan();
  const auto open = [&p](bdsm::JobTable t) { return p.table_units(t) > 0 ? 1 : 0; };
  const int strings = open(bdsm::JobTable::folds) + open(bdsm::JobTable::strings);
  const int board = audited ? 0 : open(bdsm::JobTable::modes) + open(bdsm::JobTable::ports);
  return 3 + open(bdsm::JobTable::free_ports) + strings + board + (p.groups() > 1 ? 1 : 0) +
         (ClusterTestAccess::group_begins(c) > 1 ? 1 : 0) + ClusterTestAccess::job_run_phases(c);
}

/// Twins in lockstep (the file comment) for `samples` samples: a stepped serially, b in jobs on ex
/// (bound by the caller) with caps 1 .. max_cap; the efforts at `rate` per sample; every job compared
/// by records. After each of a's steps, a.stepped(audited) (the twin's own coverage counts). `tick` feeds
/// a watchdog.
template <class T, class Twin, class Tick>
Covered lockstep(Twin& a, Twin& b, bdsm::rt::Executor& ex, int max_cap, std::int64_t samples,
                 std::uint64_t seed, double rate, Tick&& tick) {
  std::mt19937_64 rng(seed);
  Rows rows;
  rows_of(a.cl(), rows.bank_ports, rows.string_ports);
  for (int g = 0; g < a.cl().substep_groups(); ++g) {
    std::vector<int> fb, fs;
    rows_of(a.fast(g), fb, fs);
    rows.fast_bank_ports.push_back(fb);
    rows.fast_string_ports.push_back(fs);
  }
  const bdsm::t21::Recorder<T> ra(a.parts);
  const bdsm::t21::Recorder<T> rb(b.parts);
  REQUIRE(ra.same_layouts(rb));
  Covered cov;
  std::vector<Effort> efforts;
  std::int64_t k = 0;
  while (k < samples) {
    tick();
    REQUIRE(a.cl().sample_time() == b.cl().sample_time());
    a.events(k);
    b.events(k);
    int n = std::min<int>(left_in_tick(b.cl()), static_cast<int>(samples - k));
    for (int i = 1; i < n; ++i)
      if (b.event_at(k + i)) {
        n = i;
        break;
      }
    n = 1 + static_cast<int>(rng() % static_cast<unsigned>(n));
    const int cap = 1 + static_cast<int>(rng() % static_cast<unsigned>(max_cap));
    const bool audit = (rng() & 1U) != 0;
    efforts.clear();
    for (int i = 0; i < n; ++i) draw_efforts(rng, k + i, rate, rows, efforts);
    // a: serially, each sample's efforts through the per-step calls before its step.
    std::size_t e = 0;
    for (int i = 0; i < n; ++i) {
      for (; e < efforts.size() && efforts[e].sample == k + i; ++e)
        apply_effort<T>(a.cl(), [&a](int g) -> bdsm::Cluster<T>& { return a.fast(g); }, efforts[e]);
      if (audit)
        a.cl().template step<true>();
      else
        a.cl().template step<false>();
      cov.begin_phases += ClusterTestAccess::group_begins(a.cl()) > 1 ? 1 : 0;
      a.stepped(audit);
    }
    // b: the same efforts staged with their offsets, then one job.
    for (const Effort& x : efforts)
      REQUIRE(stage_effort(b.cl(), x, static_cast<int>(x.sample - k)) == bdsm::Status::ok);
    REQUIRE(b.cl().staged_inputs() == efforts.size());
    REQUIRE(one_job(ex, b.cl(), n, cap, audit) == bdsm::Status::ok);
    REQUIRE(b.cl().last_job_fault() == bdsm::Status::ok);
    REQUIRE(b.cl().staged_inputs() == 0);
    const std::string diff = compare_records(ra, rb, k + n - 1, audit);
    INFO("job at sample " << k << ", " << n << " samples, cap " << cap << ", audit " << audit << ", "
                          << efforts.size() << " efforts; " << diff);
    REQUIRE(diff.empty());
    ++cov.jobs;
    cov.audited += audit ? 1 : 0;
    cov.samples += n;
    cov.audited_samples += audit ? n : 0;
    cov.efforts += static_cast<int>(efforts.size());
    cov.max_cap = std::max(cov.max_cap, cap);
    cov.one_sample_jobs += n == 1 ? 1 : 0;
    cov.run_phase_jobs += ClusterTestAccess::job_run_phases(b.cl()) > 0 ? 1 : 0;
    cov.run_phases_seen += ClusterTestAccess::job_run_phases(b.cl());
    cov.most_phases = std::max(cov.most_phases, phases_opened(b.cl(), audit));
    k += n;
  }
  return cov;
}

/// The units each phase kind ran through a test pool with a hooked policy (TestPool::phase_units).
using PhaseUnits = std::array<std::uint64_t, bdsm::kJobPhases>;
template <class Pool>
PhaseUnits phase_units(const Pool& pool) {
  PhaseUnits n{};
  for (int k = 0; k < bdsm::kJobPhases; ++k)
    n[static_cast<std::size_t>(k)] = pool.phase_units(static_cast<std::uint32_t>(k));
  return n;
}

/// A lockstep run of c's jobs through `pool` (its coverage in cov, the pool's counts as it began in `before`)
/// opened every phase c's plan has: each kind ran every unit of its table once at every sample that opens
/// it, and none elsewhere. A job that kept a phase's units on its driver, opening none, would give the same
/// bits, so only these counts tell it from one that shares them out (whoever then runs them:
/// check_workers_share). The groups' begins open theirs where two or more have something to do: not where
/// every key is quiet (cluster_quiet.hpp); the serial twin counted those samples. The runs' phases open when
/// a pass marks two groups or more, so their count is only bounded: whole phases, some on a scene with
/// groups, at least those the jobs' last samples showed.
template <class T, class Pool>
void check_phases_opened(const bdsm::Cluster<T>& c, const Pool& pool, const PhaseUnits& before,
                         const Covered& cov) {
  const bdsm::ClusterPlan& p = c.job_plan();
  const PhaseUnits now = phase_units(pool);
  const auto all = static_cast<std::uint64_t>(cov.samples);
  const auto plain = static_cast<std::uint64_t>(cov.samples - cov.audited_samples);
  const std::uint64_t groups = p.groups() > 1 ? static_cast<std::uint64_t>(p.groups()) : 0;
  for (int k = 0; k < bdsm::kJobPhases; ++k) {
    const auto kind = static_cast<bdsm::JobPhase>(k);
    const std::uint64_t ran = now[static_cast<std::size_t>(k)] - before[static_cast<std::size_t>(k)];
    const auto units = static_cast<std::uint64_t>(p.table_units(bdsm::job_table(kind)));
    INFO("phase kind " << k << ", " << units << " units, " << all << " samples, " << plain << " plain");
    switch (kind) {
      case bdsm::JobPhase::free:
      case bdsm::JobPhase::apply:
      case bdsm::JobPhase::advance:
      case bdsm::JobPhase::free_ports:
      case bdsm::JobPhase::free_folds:
      case bdsm::JobPhase::apply_strings:
        CHECK(ran == all * units);
        break;
      case bdsm::JobPhase::apply_modes:
      case bdsm::JobPhase::apply_ports:
        CHECK(ran == plain * units);  // an audited job runs a split board's apply whole, on its driver
        break;
      case bdsm::JobPhase::group_begin:
        CHECK((groups == 0 || cov.begin_phases > 0));
        CHECK(ran == static_cast<std::uint64_t>(cov.begin_phases) * groups);
        break;
      case bdsm::JobPhase::group_commit:
        CHECK(ran == all * groups);
        break;
      case bdsm::JobPhase::group_run:
        CHECK((groups == 0 || ran > 0));
        CHECK(ran >= static_cast<std::uint64_t>(cov.run_phases_seen) * groups);
        CHECK(ran <= all * static_cast<std::uint64_t>(bdsm::kJobRunPhases) * groups);
        CHECK((groups == 0 ? ran : ran % groups) == 0);
        break;
    }
  }
}

/// The units of each phase kind that `pool`'s workers ran (participants 1 and up), added to `by_workers`.
template <class Pool>
void add_worker_units(const Pool& pool, PhaseUnits& by_workers) {
  for (int p = 1; p < pool.max_participants(); ++p)
    for (std::size_t k = 0; k < by_workers.size(); ++k)
      by_workers[k] += pool.counts(p).phase_units[k].load(std::memory_order_relaxed);
}
/// Over a whole threaded case the workers ran units of every phase kind its plans open: every kind but those
/// in `never`, which none of its plans has. Without it a job whose workers passed some kind over would pass
/// every other check, and ThreadSanitizer would not have seen that kind's units on two threads.
/// Timing-dependent, over the case's thousands of units of each kind (the least share measured 2026-12-21:
/// 345 of 7,909, at P = 2).
void check_workers_share(const PhaseUnits& by_workers, std::span<const bdsm::JobPhase> never) {
  for (int k = 0; k < bdsm::kJobPhases; ++k) {
    INFO("phase kind " << k << ": " << by_workers[static_cast<std::size_t>(k)] << " units on the workers");
    if (std::find(never.begin(), never.end(), static_cast<bdsm::JobPhase>(k)) == never.end())
      CHECK(by_workers[static_cast<std::size_t>(k)] > 0);
  }
}
/// The kinds only sub-stepped groups open, for check_workers_share.
constexpr bdsm::JobPhase kGroupKinds[] = {bdsm::JobPhase::group_begin, bdsm::JobPhase::group_run,
                                          bdsm::JobPhase::group_commit};

/// The strings' forms the PlanScene cases ask of its strings (scene_strings, StringForm), by set. Every kind
/// of string is in every role of a row in the strings form once: a run string, a per-bank one, with and
/// without a dashpot, alone on its piece and in the middle of one; and a string on no row.
/// - kUnits: every string of three rows a unit, asked through one string each: board p0 (run strings 0, 1 and
///   3), board p2 (per-bank strings 7 and 8) and bar p0 (run strings 9 and 10); board p1 and p3 stay in the
///   row form; the rowless run string 5 a unit of its own, no longer in one with 6.
/// - kSplits: a split string beside unit strings on board p0 (1, dashed, between 0 and 3), p2 (8, dashed) and
///   bar p0 (10); the rowless 5 (a run string) and 11 (per bank, dashed) split.
/// - kAll: every string split as far as it goes (more ranges asked than any has blocks or ports).
enum class Forms : std::uint8_t { kUnits, kSplits, kAll };
constexpr Forms kForms[3] = {Forms::kUnits, Forms::kSplits, Forms::kAll};
std::vector<StringForm> forms_of(Forms f) {
  switch (f) {
    case Forms::kUnits:
      return {{0, true, 1, 1}, {8, true, 1, 1}, {10, true, 1, 1}, {5, true, 1, 1}};
    case Forms::kSplits:
      return {{1, false, 2, 2}, {8, false, 2, 1}, {10, false, 1, 2}, {5, false, 1, 2}, {11, false, 1, 2}};
    case Forms::kAll:
      break;
  }
  std::vector<StringForm> all;
  for (int s = 0; s < 13; ++s) all.push_back({s, false, 3, 4});
  return all;
}

/// The most participants a threaded case runs: the test pool's spinning count (max_spin_p), and never above
/// 8, the participant bound the twins' clusters are built with (an executor of more would not bind).
int max_twin_p() { return std::min(8, bdsmtest::pool::max_spin_p()); }

/// Binds c to executor ex with wait policy Wait.
template <class T, class Wait>
void bind(bdsm::Cluster<T>& c, bdsm::rt::Executor& ex) {
  REQUIRE(c.template bind_executor<Wait>(ex) == bdsm::Status::ok);
}

/// The chords' boards in the serial executors' runs, by mode: whole, then split beside the groups.
constexpr bdsm::BoardRanges kChordRanges[3] = {{1, 1}, {5, 7}, {3, 4}};

/// Binds b to the test pool, runs lockstep() with caps up to the pool's participants, and checks that the
/// jobs opened every phase of b's plan (check_phases_opened).
template <class T, class Twin, class Pool, class Tick>
void pool_lockstep(Twin& a, Twin& b, Pool& pool, std::int64_t samples, std::uint64_t seed, double rate,
                   Tick&& tick) {
  bind<T, typename Pool::Wait>(b.cl(), pool);
  const PhaseUnits before = phase_units(pool);
  const Covered cov = lockstep<T>(a, b, pool, pool.max_participants(), samples, seed, rate, tick);
  check_phases_opened(b.cl(), pool, before, cov);
}

}  // namespace

// ---------------------------------------------------------------------------------------------------
// Identity: the job path against the serial step
// ---------------------------------------------------------------------------------------------------

// Claim: a job's samples are the serial step's, bit for bit, every state and per-sample vector the
// records show, after every job: on PlanScene (run sub-ranges, per-bank and rowless strings, two
// hosts' rows and bank units, the contact solve, junctions, one of them on a row whose strings chain
// their reactions onto its scattered e_S, and three solver ports on the plate's one port, whose
// efforts the scatter sums in port order), with and without dashpots (switched at ticks inside the
// jobs by the commit hook, so a run's dashpot path changes between samples), with strings'
// impedances moved at ticks, the hammer struck again, efforts on every kind of row staged for random
// samples of each job (two on one row now and then, -0.0 among them); through the serial executor
// with SerialSync and with SpinWait (P = 1) and one of 8 whose workers never come (caps 1-8:
// participant 0 runs every unit, in each cap's preferred order). Method: lockstep(), 3,000 samples a
// run, in float and double. Exact bits, no tolerance. Coverage: the string-row junction carries a
// force at the start of more than half the jobs, and so do all three of the plate's junctions at
// once (measured 2026-12-21: both every job but the first, 398 of 399 to 456 of 457 per run, both
// precisions).
TEMPLATE_TEST_CASE("the job path gives the serial step's bits on PlanScene, serial executors",
                   "[cluster][job]", float, double) {
  for (const bool dashpots : {false, true})
    for (int mode = 0; mode < 3; ++mode) {
      INFO("dashpots " << dashpots << ", mode " << mode);
      SerialExecutor serial;
      LoneExecutor lone(8);
      PlanTwin<TestType> a;
      PlanTwin<TestType> b;
      a.build(8, dashpots);
      b.build(8, dashpots);
      bdsm::rt::Executor& ex = mode == 2 ? static_cast<bdsm::rt::Executor&>(lone) : serial;
      if (mode == 0)
        bind<TestType, SerialSync>(b.cl(), serial);
      else
        bind<TestType, SpinWait>(b.cl(), ex);
      const Covered cov =
          lockstep<TestType>(a, b, ex, mode == 2 ? 8 : 1, 3000,
                             41U + static_cast<unsigned>(mode) + (dashpots ? 7U : 0U), 0.08, [] {});
      CHECK(cov.jobs > 100);
      CHECK(cov.audited > 20);
      CHECK(cov.efforts > 100);
      CHECK(cov.one_sample_jobs > 0);
      CHECK(a.hook.commits > 0);
      CHECK(a.hook.commits == b.hook.commits);
      if (mode == 2) CHECK(cov.max_cap == 8);
      WARN("PlanScene, dashpots " << dashpots << ", mode " << mode << ": " << cov.jobs << " jobs, "
                                  << a.loaded << " starting with the string-row junction loaded, "
                                  << a.slot_loaded << " with the plate's three");
      CHECK(a.loaded > cov.jobs / 2);
      CHECK(a.slot_loaded > cov.jobs / 2);
    }
}

// Claim: the same with sub-stepped groups (A6: each group's begin and commit units of G0 and G6, the
// passes' decisions and host solves on the driver, a pass's runs units when it runs both groups, on
// the driver when it runs one): a KeyChord's cluster with a host-rate key and two sub-stepped ones (K = 3
// and 2), every key struck and two struck again while the others ring, efforts on the host's rows (the
// board, the hammers, the strings, the sub-stepped strings' host rows) and on the groups' fast clusters (a
// sub-stepped hammer's bank, its strings' interior ports: staged through the host, added before the groups
// begin); and the chord with solves that miss (ChordTwin's Misses): the host's, in samples where the
// groups' passes solve it again, so that the failure count the job keeps for the passes and the commit is
// read; and the groups' too, so that the sample's one failure is booked from the groups' books; the
// host-rate hammer sleeping between its throws, so that a tick's discarded energy follows the groups'
// books; and the board whole (SerialSync) or split beside the groups, 5 x 7 and 3 x 4 (its 32 one-port
// elements in the port ranges, known efforts landing on them), the host-rate key's strings then units of
// their own, where a plain sample opens every phase kind there is and the runs' more than once, within the
// plan's bound: no job faults. Method: lockstep() over
// 2,400 samples through the serial executor (SerialSync, SpinWait) and one of 8 whose workers never come,
// float and double, each chord in turn. Coverage (measured 2026-12-21, every executor and both
// precisions), the host's solve missing: samples of the reference whose host failed and was solved again
// (96, of 149 Newton failures of the host; without misses none); the groups' too: samples in which a group
// failed alone (6), both did (31 or 32) and one did with the host (85); in every run, jobs whose last
// sample opened a phase for the runs (6 to 13 jobs); over the runs, audited ticks that put the hammer to
// sleep (5 to 11 a run), and with the board split a plain sample of more phases than there are kinds.
TEMPLATE_TEST_CASE("the job path gives the serial step's bits with sub-stepped keys, serial executors",
                   "[cluster][job]", float, double) {
  int slept_audited = 0;
  int most_phases = 0;  // with the board split
  // The chords: without the added partial and each kind of misses; with it and none.
  constexpr std::pair<Misses, bool> kChords[] = {
      {Misses::none, false}, {Misses::host, false}, {Misses::all, false}, {Misses::none, true}};
  for (const auto& [misses, added] : kChords)
    for (int mode = 0; mode < 3; ++mode) {
      INFO("misses " << static_cast<int>(misses) << ", mode " << mode << ", added partial " << added);
      SerialExecutor serial;
      LoneExecutor lone(8);
      ChordTwin<TestType> a;
      ChordTwin<TestType> b;
      a.build(8, misses, {}, false, added);
      b.build(8, misses, kChordRanges[mode], mode > 0, added);
      REQUIRE(a.cl().substep_groups() == 2);
      bdsm::rt::Executor& ex = mode == 2 ? static_cast<bdsm::rt::Executor&>(lone) : serial;
      if (mode == 0)
        bind<TestType, SerialSync>(b.cl(), serial);
      else
        bind<TestType, SpinWait>(b.cl(), ex);
      const Covered cov = lockstep<TestType>(
          a, b, ex, mode == 2 ? 8 : 1, 2400,
          71U + static_cast<unsigned>(mode) + 5U * static_cast<unsigned>(misses), 0.1, [] {});
      CHECK(cov.jobs > 80);
      CHECK(cov.efforts > 100);
      CHECK((cov.run_phase_jobs > 0) == !added);  // with it no group runs twice, nor the host
      if (added) CHECK(a.cl().substep_max_solves() == 1);
      if (mode > 0) most_phases = std::max(most_phases, cov.most_phases);
      WARN("chord, misses " << static_cast<int>(misses) << ", mode " << mode
                            << (added ? ", with" : ", without") << " the added partial: Newton failures "
                            << a.cl().newton_failures() << ", the host's in " << a.failed_with_passes
                            << " samples the groups' passes solved again; a group failed alone in "
                            << a.group_failed_alone << " samples, with the host in "
                            << a.group_failed_with_host << ", with the other in " << a.groups_failed_together
                            << "; at most " << a.cl().substep_max_solves() << " host solves a sample; "
                            << cov.run_phase_jobs << " of " << cov.jobs
                            << " jobs ended on a sample with a phase of runs, the most phases there "
                            << cov.most_phases << "; the hammer slept at " << a.slept_audited
                            << " audited ticks");
      slept_audited += a.slept_audited;
      if (misses != Misses::none) CHECK(a.failed_with_passes > 0);
      if (misses == Misses::all) {
        CHECK(a.group_failed_alone > 0);
        CHECK(a.group_failed_with_host > 0);
        CHECK(a.groups_failed_together > 0);
      }
    }
  CHECK(slept_audited > 0);
  CHECK(most_phases > bdsm::kJobPhases);
}

// Claim: the job path gives the serial step's bits where the cap on a sample's host solves decides: at the
// P_max-th solve no group runs again, however many runs it has left (ADR-0002 6.10), and the job's driver
// knows that solve from its own count. Eight keys on one segment, thrown again or let go at random every
// seventh sample (CapTwin), efforts on every row now and then, their board whole and split (kChordRanges),
// the two host-rate keys' strings units of their own beside the split board, on the two rows all eight keys
// share, so that each fold chains sub-stepped strings' terms and the units' in string order.
// Method: lockstep() over 6,000 samples through the serial executor (SerialSync, SpinWait) and one of 8 whose
// workers never come, float and double. Exact bits. Coverage: in float, a sample the cap decides in each of
// the three runs. Which samples those are hangs on the last bits, so on the machine, and a run may hold none
// (47 of 180 did, 60 seeds in each mode on an Apple M2, 2026-12-24; the others held up to 6): then the next
// draw of the events is run, of 16 at most. In double no run held one, and the first draw is enough. In every
// run, jobs whose last sample opened a phase for the runs (221 to 427 of some 2,400).
TEMPLATE_TEST_CASE("the job path gives the serial step's bits where the cap on host solves decides",
                   "[cluster][job]", float, double) {
  constexpr bool kFloat = std::is_same_v<TestType, float>;
  constexpr std::uint32_t kFirst = CapTwin<TestType>::kSeed;
  constexpr std::uint32_t kSeeds = kFloat ? 16 : 1;
  for (int mode = 0; mode < 3; ++mode) {
    int capped = 0;
    for (std::uint32_t seed = kFirst; capped == 0 && seed < kFirst + kSeeds; ++seed) {
      INFO("mode " << mode << ", events' seed " << seed);
      SerialExecutor serial;
      LoneExecutor lone(8);
      CapTwin<TestType> a;
      CapTwin<TestType> b;
      a.build(8, seed);
      b.build(8, seed, kChordRanges[mode], mode > 0);
      REQUIRE(a.cl().substep_groups() == 6);
      bdsm::rt::Executor& ex = mode == 2 ? static_cast<bdsm::rt::Executor&>(lone) : serial;
      if (mode == 0)
        bind<TestType, SerialSync>(b.cl(), serial);
      else
        bind<TestType, SpinWait>(b.cl(), ex);
      const Covered cov = lockstep<TestType>(a, b, ex, mode == 2 ? 8 : 1, 6000,
                                             1100U + static_cast<unsigned>(mode), 0.02, [] {});
      WARN("eight keys, mode " << mode << ", seed " << seed << ": " << a.capped
                               << " samples held at the cap, at most " << a.cl().substep_max_solves()
                               << " host solves a sample; " << cov.run_phase_jobs << " of " << cov.jobs
                               << " jobs ended on a sample with a phase of runs, the most "
                               << "phases there " << cov.most_phases);
      CHECK(cov.run_phase_jobs > 0);
      capped = a.capped;
    }
    if constexpr (kFloat) CHECK(capped > 0);
  }
}

// Claim: the job path gives the serial step's bits where a group is first found closable at the P_max-th host
// solve or after it: it runs there and the host is solved again (ADR-0002 6.10), so a sample takes five or
// six host solves, a pass's runs in the fourth phase of runs (the last a sample may open, kJobRunPhases: with
// the board split, a plain sample then opens as many phases as a plan allows but the strings form's two,
// which no key here can have: all six are sub-stepped) and the next pass's on the driver. A group that
// started earlier and still misses there with a run to spare does not run again, at that solve or at either
// after it (LateTwin's `wild`; the job's count of solves alone says so). (The first round's mutant that ended
// the passes at the P_max-th solve, the second's that knew the last solve only there and the third's that
// knew it there and at the next alone passed every other test.) Method: lockstep() over LateTwin's schedule
// (late_starts), a job for each of its samples, the board whole and split (kChordRanges), through the serial
// executor (SerialSync, SpinWait) and one of 8 whose workers never come, float and double; the wild one, in
// float alone, over the first of 48 seeds whose 6,000 samples hold a sample with such a miss after six solves
// (14 of 60 seeds did). Exact bits. Coverage (measured 2026-12-21): samples solved more than P_max times, in
// both precisions (40 or more in 6,000 samples in float, 6 in double); in float, two groups started at the
// solve after the P_max-th, whose runs the driver takes, a sample of all those phases, and in every run of
// the wild schedule a miss with runs to spare after six solves.
TEMPLATE_TEST_CASE(
    "the job path gives the serial step's bits where a group starts at the last host solve or later",
    "[cluster][job]", float, double) {
  constexpr bool kFloat = std::is_same_v<TestType, float>;
  int late = 0;
  int late_pairs = 0;
  int most_phases = 0;
  // The schedules: keys 0 and 1 thrown at their times (float has the samples ten times as often), then wild.
  std::vector<std::pair<std::uint32_t, std::vector<LateStart>>> schedules;
  schedules.emplace_back(0U, late_starts<TestType>(12000, kFloat ? 10 : 5, 0U));
  if constexpr (kFloat) {
    for (std::uint32_t seed = 3; seed < 51 && schedules.size() < 2; ++seed)
      if (std::vector<LateStart> s = late_starts<TestType>(6000, 1, seed); !s.empty())
        schedules.emplace_back(seed, std::move(s));
    REQUIRE(schedules.size() == 2);
  }
  for (const auto& [wild, schedule] : schedules) {
    REQUIRE_FALSE(schedule.empty());
    for (int mode = 0; mode < 3; ++mode) {
      INFO("wild " << wild << ", mode " << mode);
      SerialExecutor serial;
      LoneExecutor lone(8);
      LateTwin<TestType> a;
      LateTwin<TestType> b;
      a.build(8, wild);
      b.build(8, wild, kChordRanges[mode]);
      a.schedule = b.schedule = schedule;
      bdsm::rt::Executor& ex = mode == 2 ? static_cast<bdsm::rt::Executor&>(lone) : serial;
      if (mode == 0)
        bind<TestType, SerialSync>(b.cl(), serial);
      else
        bind<TestType, SpinWait>(b.cl(), ex);
      const Covered cov = lockstep<TestType>(a, b, ex, mode == 2 ? 8 : 1, schedule.back().sample + 8,
                                             1300U + static_cast<unsigned>(mode), 0.0, [] {});
      WARN("late starts, wild " << wild << ", mode " << mode << ": " << a.late
                                << " samples solved more than P_max times, at most " << a.max_solves
                                << " host solves; a thrown key's group missed with runs to spare in "
                                << a.spared << " of them, two groups started after the P_max-th in "
                                << a.late_pairs << "; the most phases a job's last sample opened "
                                << cov.most_phases);
      if (wild != 0) {
        CHECK(a.spared > 0);
        CHECK(a.max_solves == bdsm::SubstepGroup<TestType>::kMaxPasses + 2);
      }
      late += a.late;
      late_pairs += a.late_pairs;
      most_phases = std::max(most_phases, cov.most_phases);
    }
  }
  CHECK(late > 0);
  if constexpr (kFloat) {
    CHECK(late_pairs > 0);
    CHECK(most_phases == bdsm::kJobPhasesPerSample - 2);  // R1c and R4s need a host-rate string
  }
}

// Claim: with the test pool's threads (participants 1 .. P - 1 claiming units beside the caller), the hooked
// spin policy and every seeded control on (workers late, absent, delayed inside units and before claims, a
// perturbed claim order, the straggler), and the caller under flush-to-zero (DenormalGuard) at odd P, which
// the workers take from it (rt/job.hpp's rule R9), the job path still gives the serial step's bits on
// PlanScene, on the chord, without misses and with each kind of them (ChordTwin's Misses), and on the eight
// keys (CapTwin), the chords' board split 4 x 5 and their host-rate strings units at even P, at P = 2 ..
// max_twin_p() (8, or 4 under
// ThreadSanitizer unless BDSM_P3_MAX_P says more; never above the cores) with a random cap per job; and every
// phase of the plan opened (check_phases_opened: G0's, G6's and the runs' among them), the workers ran units
// of every kind (check_workers_share), and, where they are made to miss, the host's solve failed in a sample
// its groups' passes solved again and the groups' failed. No race (ThreadSanitizer, in the tsan label), no
// hang (the watchdog). Method: lockstep() as above, 1,200 samples per scene and P, float and double.
TEMPLATE_TEST_CASE("the job path gives the serial step's bits with the test pool's threads",
                   "[cluster][job][tsan]", float, double) {
  using Pool = bdsmtest::pool::TestPool<bdsmtest::pool::HookedSpinWait>;
  const int max_p = max_twin_p();  // 4 under TSan, BDSM_P3_MAX_P = 8 under ci_local.sh tsan
  if (max_p < 2) SKIP("one core: no worker to run beside the caller");
  PhaseUnits by_workers{};
  for (int P = 2; P <= max_p; ++P) {
    INFO("P " << P);
    typename Pool::Options o;
    o.workers = P - 1;
    o.controls = bdsmtest::pool::all_controls(500U + static_cast<std::uint64_t>(P));
    Pool pool(o);  // before the twins: the clusters quiesce it as they go
    bdsmtest::Watchdog wd("the job path with threads", [&pool](std::FILE* f) { pool.dump(f); });
    std::optional<bdsm::DenormalGuard> ftz;  // the caller's floating-point control, which the workers copy
    if (P % 2 == 1) ftz.emplace();
    {
      PlanTwin<TestType> a;
      PlanTwin<TestType> b;
      a.build(8, true);
      b.build(8, true);
      pool_lockstep<TestType>(a, b, pool, 1200, 300U + static_cast<unsigned>(P), 0.08, [&wd] { wd.tick(); });
    }
    const bdsm::BoardRanges ranges =
        P % 2 == 0 ? bdsm::BoardRanges{4, 5} : bdsm::BoardRanges{};  // split at even P
    for (const Misses misses : {Misses::none, Misses::host, Misses::all}) {
      ChordTwin<TestType> a;
      ChordTwin<TestType> b;
      a.build(8, misses);
      b.build(8, misses, ranges, P % 2 == 0);
      pool_lockstep<TestType>(a, b, pool, 1200,
                              400U + static_cast<unsigned>(P) + 50U * static_cast<unsigned>(misses), 0.1,
                              [&wd] { wd.tick(); });
      if (misses != Misses::none) CHECK(a.failed_with_passes > 0);
      if (misses == Misses::all) CHECK(a.group_failed_alone + a.group_failed_with_host > 0);
    }
    {
      CapTwin<TestType> a;
      CapTwin<TestType> b;
      a.build(8, a.kSeed);
      b.build(8, b.kSeed, ranges, P % 2 == 0);
      pool_lockstep<TestType>(a, b, pool, 1200, 1150U + static_cast<unsigned>(P), 0.02, [&wd] { wd.tick(); });
    }
    pool.quiesce();
    std::uint64_t units = 0;
    for (int w = 1; w < P; ++w) units += pool.counts(w).units.load(std::memory_order_relaxed);
    WARN("job path with threads, P " << P << ": worker units " << units);
    CHECK(units > 0);
    add_worker_units(pool, by_workers);
  }
  check_workers_share(by_workers, {});
}

// Claim: with PlanScene's board split into mode and port ranges (five splits, one of them clamped to
// its 12 modes and 6 ports), a job's samples are still the serial step's, bit for bit, every state and
// per-sample vector the records show (the board's modes and its port rows among them), with and without
// dashpots: a plain job runs the board's free pass as R1's mode ranges and R1b's port ranges and its
// apply as the driver's part, then B4a's mode ranges and B4b's port ranges; an audited one its free
// pass so and its apply whole on the driver. Known efforts land on the board's rows in random samples
// (the efforts' term of both mode-range passes; this board has no one-port elements, the chords' split
// board has). Through the serial executor with SerialSync and with SpinWait (P = 1) and one of 8 whose
// workers never come (caps 1-8: participant 0 runs every unit, in each cap's preferred order). Method:
// lockstep(), 1,200 samples a run, the serial twin unsplit (the serial step reads no plan), float and
// double. Exact bits, no tolerance.
TEMPLATE_TEST_CASE(
    "the job path gives the serial step's bits on PlanScene with its board split, serial executors",
    "[cluster][job]", float, double) {
  const std::pair<int, int> splits[] = {{2, 3}, {12, 6}, {5, 1}, {1, 6}, {40, 9}};
  unsigned run = 0;
  for (const auto& [m, q] : splits)
    for (int mode = 0; mode < 3; ++mode, ++run) {
      const bool dashpots = run % 2 == 1;
      INFO("split " << m << " x " << q << ", dashpots " << dashpots << ", mode " << mode);
      SerialExecutor serial;
      LoneExecutor lone(8);
      PlanTwin<TestType> a;
      PlanTwin<TestType> b;
      a.build(8, dashpots);
      b.build(8, dashpots, m, q);
      REQUIRE(b.cl().job_plan().mode_ranges() == std::min(m, 12));
      REQUIRE(b.cl().job_plan().port_ranges() == std::min(q, 6));
      bdsm::rt::Executor& ex = mode == 2 ? static_cast<bdsm::rt::Executor&>(lone) : serial;
      if (mode == 0)
        bind<TestType, SerialSync>(b.cl(), serial);
      else
        bind<TestType, SpinWait>(b.cl(), ex);
      const Covered cov = lockstep<TestType>(a, b, ex, mode == 2 ? 8 : 1, 1200, 600U + run, 0.08, [] {});
      CHECK(cov.jobs > 40);
      CHECK(cov.audited > 5);
      CHECK(cov.audited < cov.jobs);
      CHECK(cov.efforts > 40);
      if (mode == 2) CHECK(cov.max_cap == 8);
    }
}

// Claim: with rows of PlanScene in the strings form, a job's samples are still the serial step's, bit for
// bit, every state and per-sample vector the records show (each row's R0H, each string's R0, reaction,
// boundary and audit among them): each string of such a row a unit of its own, or split into mode and port
// ranges, for the passes over its modes, and between the passes the row's two folds, chaining every string's
// free reaction and reaction in string order (job_plan.hpp's "The strings form"; ADR-0003 15.4). Sets of
// forms (kForms): three rows' strings units beside two rows in the row form; one split string on each of
// those rows, two on no row; every string split. Run strings and per-bank ones, dashed and not, hung on two
// hosts and on none, a contact's solved effort on three, known efforts on every row (the efforts' term of
// both range passes, and a run's precomputed sums declined), with dashpots switched and impedances moved at
// ticks inside the jobs; the board whole, and split beside them. Through the serial executor with SerialSync
// and with SpinWait (P = 1) and one of 8 whose workers never come (caps 1-8). Method: lockstep(), 1,500
// samples a run, the serial twin asked for nothing (the serial step reads no plan), float and double. Exact
// bits, no tolerance.
TEMPLATE_TEST_CASE(
    "the job path gives the serial step's bits on PlanScene with rows in the strings form, serial executors",
    "[cluster][job][strings]", float, double) {
  unsigned run = 0;
  for (const Forms f : kForms)
    for (const bool dashpots : {false, true})
      for (int mode = 0; mode < 3; ++mode, ++run) {
        INFO("forms " << static_cast<int>(f) << ", dashpots " << dashpots << ", mode " << mode);
        SerialExecutor serial;
        LoneExecutor lone(8);
        PlanTwin<TestType> a;
        PlanTwin<TestType> b;
        a.build(8, dashpots);
        b.build(8, dashpots, mode == 1 ? 4 : 1, mode == 1 ? 3 : 1, forms_of(f));
        const bdsm::ClusterPlan& p = b.cl().job_plan();
        CHECK(p.string_units() == (f == Forms::kUnits ? 7 : f == Forms::kSplits ? 4 : 0));
        CHECK((p.string_port_ranges() > 0) == (f != Forms::kUnits));
        CHECK(p.table_units(bdsm::JobTable::folds) == (f == Forms::kUnits ? 3 : f == Forms::kSplits ? 5 : 8));
        bdsm::rt::Executor& ex = mode == 2 ? static_cast<bdsm::rt::Executor&>(lone) : serial;
        if (mode == 0)
          bind<TestType, SerialSync>(b.cl(), serial);
        else
          bind<TestType, SpinWait>(b.cl(), ex);
        const Covered cov = lockstep<TestType>(a, b, ex, mode == 2 ? 8 : 1, 1500, 640U + run, 0.08, [] {});
        CHECK(cov.jobs > 50);
        CHECK(cov.audited > 5);
        CHECK(cov.audited < cov.jobs);
        CHECK(cov.efforts > 50);
        CHECK(a.hook.commits > 0);
        CHECK(a.loaded > cov.jobs / 2);
        if (mode == 2) CHECK(cov.max_cap == 8);
      }
}

// Claim: strings of every port count the fused kernels take, one to four bank ports, in a run and per bank on
// each storage (a layout's blocked columns, the strings' own arenas), and of five and six (the generic path),
// on a row and on none, give the serial step's bits as units, split into ranges and in the row form, with a
// known and a solved effort on every interior port. T21's scenes have none of one bank port, none of four
// stepped per bank, and no solved effort on a split string past its second port. Method: KernelsTwin's five
// strings of 1 to 6 bank ports, in four sets of forms (a unit each; each in 2 mode ranges and a port range;
// each in as many ranges as it has blocks and ports, 9 asked; nothing asked, the row form), efforts on the
// board's and the strings' ports;
// lockstep(), 400 samples a run, through the serial executor with SerialSync and one of 8 whose workers never
// come, one of the two with the layout's runs and the other without them, turn about; under IEEE and
// flush-to-zero in turn; float and double. Exact bits.
TEMPLATE_TEST_CASE("the job path gives the serial step's bits for every port count of a string's kernels",
                   "[cluster][job][strings]", float, double) {
  std::vector<std::vector<StringForm>> sets(4);
  for (int s = 0; s < KernelsTwin<TestType>::kStrings; ++s) {
    sets[0].push_back({s, true, 1, 1});
    sets[1].push_back({s, false, 2, 1});
    sets[2].push_back({s, false, 9, 9});
  }
  unsigned run = 0;
  for (int interior = 0; interior <= 5; ++interior)
    for (std::size_t f = 0; f < sets.size(); ++f)
      for (const bool workers : {false, true}) {
        ++run;
        const bool runs = (run / 2) % 2 == 0;  // on, off, off, on: each set of forms once with, once not
        INFO("bank ports " << interior + 1 << ", forms " << f << ", 8 participants " << workers << ", runs "
                           << runs);
        std::optional<bdsm::DenormalGuard> ftz;
        if (run % 3 == 0) ftz.emplace();
        SerialExecutor serial;
        LoneExecutor lone(8);
        KernelsTwin<TestType> a;
        KernelsTwin<TestType> b;
        a.build(8, {}, interior, runs);
        b.build(8, sets[f], interior, runs);
        const bdsm::ClusterPlan& p = b.cl().job_plan();
        // Units: the three on rows (a string on no row is its own row unit). Split: all five, 9 x 9 clamped
        // to blocks of 8 slots with one or two ports and 4 with three or four, and to the ports; with more
        // the cuts fall anywhere. The row form: neither.
        CHECK(p.string_units() == (f == 0 ? 3 : 0));
        CHECK((p.string_mode_ranges() > 0) == (f == 1 || f == 2));
        CHECK(p.string_port_ranges() == (f == 1 ? 5 : f == 2 ? 5 * (interior + 1) : 0));
        if (workers)
          bind<TestType, SpinWait>(b.cl(), lone);
        else
          bind<TestType, SerialSync>(b.cl(), serial);
        bdsm::rt::Executor& ex = workers ? static_cast<bdsm::rt::Executor&>(lone) : serial;
        const Covered cov = lockstep<TestType>(a, b, ex, ex.max_participants(), 400, 1900U + run, 0.2, [] {});
        CHECK(cov.jobs > 10);
        CHECK(cov.audited > 0);
        CHECK(cov.audited < cov.jobs);
      }
}

// Claim: a string whose bank holds a one-port element, which no fused range form steps, stays whole when
// ranges are asked of it (PlanString::splits, read from the bank): a unit of its own beside its row's split
// strings, or on no row the row unit it always is; and its element moves in a job as in step(). Method:
// KernelsTwin's five strings, an element on the bank of each per-bank one, 2 x 1 ranges asked of all five;
// lockstep(), 400 samples, through an executor of 8 whose workers never come; float and double. Exact bits.
TEMPLATE_TEST_CASE("a string whose bank holds a one-port element is not split, and its element moves",
                   "[cluster][job][strings]", float, double) {
  std::vector<StringForm> forms;
  for (int s = 0; s < KernelsTwin<TestType>::kStrings; ++s) forms.push_back({s, false, 2, 1});
  LoneExecutor lone(8);
  KernelsTwin<TestType> a;
  KernelsTwin<TestType> b;
  a.build(8, {}, 1, true, true);
  b.build(8, forms, 1, true, true);
  const bdsm::ClusterPlan& p = b.cl().job_plan();
  for (const int s : {0, 1, 4}) CHECK(p.string(s).role == bdsm::StringRole::split);
  CHECK(p.string(2).role == bdsm::StringRole::unit);
  CHECK(p.string(3).role == bdsm::StringRole::row);
  bind<TestType, SpinWait>(b.cl(), lone);
  const Covered cov = lockstep<TestType>(a, b, lone, 8, 400, 1990U, 0.2, [] {});
  CHECK(cov.jobs > 10);
  for (const std::size_t s : {std::size_t{2}, std::size_t{3}}) {
    CHECK(b.strings[s]->bank().element_velocity(0) != 0.0);
    CHECK(b.strings[s]->bank().element_velocity(0) == a.strings[s]->bank().element_velocity(0));
  }
}

// Claim: a host update that renumbers the host rows inside a job leaves the job on the serial step's bits:
// each row's strings chain their R0H into the row they name now, not into the plan's, whether the row is in
// the row form, or its string a unit of its own or split. Method: BoardTwin's rows in two orders by turns, a
// tick inside a job changing them, string 1 a unit, 2 split and 0 and 3 in the row form; lockstep(), 1,000
// samples a run, through the serial executor with SerialSync and with SpinWait and one of 8 whose workers
// never come; float and double. Exact bits. Coverage: more than 300 of the reference's samples with the rows
// in each order.
TEMPLATE_TEST_CASE("the job path gives the serial step's bits where a tick renumbers the host rows",
                   "[cluster][job][strings]", float, double) {
  for (int mode = 0; mode < 3; ++mode) {
    INFO("mode " << mode);
    SerialExecutor serial;
    LoneExecutor lone(8);
    BoardTwin<TestType> a;
    BoardTwin<TestType> b;
    a.build(8, {}, 1, true);
    b.build(8, {{1, true, 1, 1}, {2, false, 2, 2}}, 1, true);
    const bdsm::ClusterPlan& p = b.cl().job_plan();
    REQUIRE(p.string(0).role == bdsm::StringRole::row);
    REQUIRE(p.string(1).role == bdsm::StringRole::unit);
    REQUIRE(p.string(2).role == bdsm::StringRole::split);
    REQUIRE(p.string(3).role == bdsm::StringRole::row);
    bdsm::rt::Executor& ex = mode == 2 ? static_cast<bdsm::rt::Executor&>(lone) : serial;
    if (mode == 0)
      bind<TestType, SerialSync>(b.cl(), serial);
    else
      bind<TestType, SpinWait>(b.cl(), ex);
    const Covered cov = lockstep<TestType>(a, b, ex, mode == 2 ? 8 : 1, 1000,
                                           1700U + static_cast<unsigned>(mode), 0.2, [] {});
    CHECK(cov.jobs > 30);
    CHECK(cov.efforts > 100);
    CHECK(a.behind > 300);
    CHECK(a.in_place > 300);
  }
}

// Claim: a known effort left on an interior port that its string no longer has is dropped by a job as by
// step(): the efforts' row is the cluster's, so a string initialized again with one interior port fewer
// leaves the effort in the slot that is now its boundary port's (beta's), which the string's passes must read
// as 0. Method: BoardTwin's strings of 3 to 6 interior ports, an effort on each one's last port and on its
// first, then every string made again with one port fewer and the cluster prepared, on both twins; then
// lockstep() for 96 samples: strings in the row form, as units and split, of three and four bank ports (the
// fused kernels' range form) and of five and six (the generic one, whose units read beta's slot of the row);
// serial executor and one of 8 whose workers never come; float and double. Exact bits.
TEMPLATE_TEST_CASE("a known effort left on a port its string no longer has is dropped, as step() drops it",
                   "[cluster][job][strings]", float, double) {
  for (int interior = 2; interior <= 5; ++interior)
    for (const bool workers : {false, true}) {
      INFO("strings made again with " << interior << " interior ports, 8 participants " << workers);
      SerialExecutor serial;
      LoneExecutor lone(8);
      BoardTwin<TestType> a;
      BoardTwin<TestType> b;
      a.build(8, {}, interior + 1, false);
      b.build(8, {{1, true, 1, 1}, {2, false, 2, 2}, {3, false, 3, interior + 1}}, interior + 1, false);
      bdsm::rt::Executor& ex = workers ? static_cast<bdsm::rt::Executor&>(lone) : serial;
      bind<TestType, SpinWait>(b.cl(), ex);
      const unsigned seed = 1800U + 2U * static_cast<unsigned>(interior) + (workers ? 1U : 0U);
      (void)lockstep<TestType>(a, b, ex, ex.max_participants(), 70, seed, 0.2, [] {});
      for (BoardTwin<TestType>* x : {&a, &b}) {
        for (int s = 0; s < BoardTwin<TestType>::kStrings; ++s) {
          x->cl().external_string_effort(s, interior, 0.4);  // the port that goes
          x->cl().external_string_effort(s, 0, -0.03);
        }
        x->reshape(interior);
      }
      REQUIRE(b.cl().job_plan().string(2).role == bdsm::StringRole::split);
      REQUIRE(b.cl().job_plan().string(3).role == bdsm::StringRole::split);
      const Covered cov = lockstep<TestType>(a, b, ex, ex.max_participants(), 96, seed + 100U, 0.2, [] {});
      CHECK(cov.jobs >= 3);
    }
}

// Claim: a job that splits two boards at once gives the serial step's bits: each range unit reads and
// writes its own bank's modes, ports and rows, whichever bank it is. BoardPair's boards A (bank 1: 9 modes, 5
// ports) and B (bank 3: 14 modes, 7 ports) with the bar, a host bank never split, between them, efforts on
// every bank's and string's rows; both split, one of them clamped (12 mode ranges asked of A's 9 modes) and
// into a range per mode and port, and one whole beside the other; the bar whole and stepped whole also where
// a split was asked of it (four ports: off the generic path). The plan holds the ranges bank by bank.
// Method: lockstep(), 1,400 samples a run, through the serial executor with SerialSync and with SpinWait and
// one of 8 whose workers never come; the serial twin unsplit; float and double. Exact bits. Coverage: the
// boards' spring carries a force at the start of more than half the jobs.
TEMPLATE_TEST_CASE("the job path gives the serial step's bits with two boards split at once",
                   "[cluster][job]", float, double) {
  using Split = std::pair<int, int>;
  struct Asked {
    Split a, b, bar;
  };
  const Asked splits[] = {{{3, 2}, {4, 3}, {1, 1}}, {{12, 5}, {1, 7}, {2, 2}}, {{1, 1}, {5, 2}, {3, 1}}};
  unsigned run = 0;
  for (const auto& [sa, sb, sbar] : splits)
    for (int mode = 0; mode < 3; ++mode, ++run) {
      INFO("A " << sa.first << " x " << sa.second << ", B " << sb.first << " x " << sb.second << ", the bar "
                << sbar.first << " x " << sbar.second << ", mode " << mode);
      SerialExecutor serial;
      LoneExecutor lone(8);
      PairTwin<TestType> a;
      PairTwin<TestType> b;
      a.build(8);
      b.build(8, sa, sb, sbar);
      using Pair = bdsmtest::plan::BoardPair<TestType>;
      const bdsm::ClusterPlan& p = b.cl().job_plan();
      const bool whole = sa.first == 1 && sa.second == 1;
      REQUIRE(p.bank(Pair::kA).role == (whole ? bdsm::BankRole::whole : bdsm::BankRole::split));
      REQUIRE(p.bank(Pair::kBar).role == bdsm::BankRole::whole);
      REQUIRE(p.bank(Pair::kB).role == bdsm::BankRole::split);
      const int modes_a = whole ? 0 : std::min(sa.first, 9);
      const int ports_a = whole ? 0 : sa.second;
      REQUIRE(p.mode_ranges() == modes_a + sb.first);
      REQUIRE(p.port_ranges() == ports_a + sb.second);
      for (int r = 0; r < p.mode_ranges(); ++r)
        REQUIRE(p.mode_range(r).part == (r < modes_a ? Pair::kA : Pair::kB));
      for (int r = 0; r < p.port_ranges(); ++r)
        REQUIRE(p.port_range(r).part == (r < ports_a ? Pair::kA : Pair::kB));
      bdsm::rt::Executor& ex = mode == 2 ? static_cast<bdsm::rt::Executor&>(lone) : serial;
      if (mode == 0)
        bind<TestType, SerialSync>(b.cl(), serial);
      else
        bind<TestType, SpinWait>(b.cl(), ex);
      const Covered cov = lockstep<TestType>(a, b, ex, mode == 2 ? 8 : 1, 1400, 900U + run, 0.1, [] {});
      CHECK(cov.jobs > 40);
      CHECK(cov.audited > 5);
      CHECK(cov.audited < cov.jobs);
      CHECK(cov.efforts > 40);
      CHECK(a.coupled > cov.jobs / 2);
    }
}

// Claim: the same on wide boards, whose effort rows stand behind the other banks' (Cluster::bank_row) and
// whose columns the bank finds through its arena: 40 and 70 ports, both wide; 32 and 33, the most that is not
// wide and the least that is. Each is whole, split in two, or split into a range per port. Method: as above.
TEMPLATE_TEST_CASE("the job path gives the serial step's bits with wide boards", "[cluster][job][wide]",
                   float, double) {
  using Split = std::pair<int, int>;
  struct Asked {
    Split ports, a, b;
  };
  const Asked runs[] = {{{40, 70}, {1, 1}, {1, 1}},
                        {{40, 70}, {3, 2}, {4, 9}},
                        {{40, 70}, {9, 40}, {1, 1}},
                        {{32, 33}, {2, 3}, {2, 33}}};
  unsigned run = 0;
  for (const Asked& r : runs)
    for (const bool workers : {false, true}) {
      INFO("A of " << r.ports.first << " ports " << r.a.first << " x " << r.a.second << ", B of "
                   << r.ports.second << " ports " << r.b.first << " x " << r.b.second << ", 8 participants "
                   << workers);
      SerialExecutor serial;
      LoneExecutor lone(8);
      PairTwin<TestType> a;
      PairTwin<TestType> b;
      a.build(8, {1, 1}, {1, 1}, {1, 1}, r.ports);
      b.build(8, r.a, r.b, {1, 1}, r.ports);
      using Pair = bdsmtest::plan::BoardPair<TestType>;
      REQUIRE(b.cl().job_plan().bank(Pair::kA).role ==
              (r.a == Split{1, 1} ? bdsm::BankRole::whole : bdsm::BankRole::split));
      REQUIRE(b.cl().job_plan().bank(Pair::kB).role ==
              (r.b == Split{1, 1} ? bdsm::BankRole::whole : bdsm::BankRole::split));
      bdsm::rt::Executor& ex = workers ? static_cast<bdsm::rt::Executor&>(lone) : serial;
      bind<TestType, SpinWait>(b.cl(), ex);
      const Covered cov =
          lockstep<TestType>(a, b, ex, ex.max_participants(), 1000, 2300U + run++, 0.4, [] {});
      CHECK(cov.jobs > 25);
      CHECK(cov.audited > 3);
      CHECK(cov.efforts > 200);
      CHECK(a.coupled > cov.jobs / 2);
    }
}

// Claim: the same with the test pool's threads (the hooked spin policy, every seeded control on, the
// caller under flush-to-zero at odd P, which the workers take from it), at P = 2 .. max_twin_p() with
// a random cap per job, the board split 3 x 2 and 12 x 6 (a unit per mode and per port), BoardPair's two
// boards split at once (3 x 2 and 4 x 3), and the board split beside rows in the strings form, their strings
// units or split (kForms): the job's bits are the serial step's, every phase of the plan opened, R1b, B4a and
// B4b, R1c and R4s among them (check_phases_opened), and the workers ran units of every kind
// (check_workers_share). No race (ThreadSanitizer, in the tsan label): a range unit writes its own range of
// its board or string alone, the port ranges read the modes only after the completion count that closes the
// mode ranges, and a row's fold reads its strings' terms only after the count that closes them. No hang (the
// watchdog). Method: lockstep(), 1,200 samples per split and P, float and double.
TEMPLATE_TEST_CASE("the job path gives the serial step's bits on PlanScene with its parts split, threads",
                   "[cluster][job][tsan]", float, double) {
  using Pool = bdsmtest::pool::TestPool<bdsmtest::pool::HookedSpinWait>;
  const int max_p = max_twin_p();  // 4 under TSan, BDSM_P3_MAX_P = 8 under ci_local.sh tsan
  if (max_p < 2) SKIP("one core: no worker to run beside the caller");
  PhaseUnits by_workers{};
  const std::pair<int, int> splits[] = {{3, 2}, {12, 6}};
  for (int P = 2; P <= max_p; ++P) {
    INFO("P " << P);
    typename Pool::Options o;
    o.workers = P - 1;
    o.controls = bdsmtest::pool::all_controls(800U + static_cast<std::uint64_t>(P));
    Pool pool(o);  // before the twins: the clusters quiesce it as they go
    bdsmtest::Watchdog wd("the split parts' job path with threads", [&pool](std::FILE* f) { pool.dump(f); });
    std::optional<bdsm::DenormalGuard> ftz;  // the caller's floating-point control, which the workers copy
    if (P % 2 == 1) ftz.emplace();
    for (const auto& [m, q] : splits) {
      INFO("split " << m << " x " << q);
      PlanTwin<TestType> a;
      PlanTwin<TestType> b;
      a.build(8, true);
      b.build(8, true, m, q);
      pool_lockstep<TestType>(a, b, pool, 1200, 700U + static_cast<unsigned>(P * 16 + m), 0.08,
                              [&wd] { wd.tick(); });
    }
    for (const Forms f : kForms) {
      INFO("the strings' forms " << static_cast<int>(f));
      PlanTwin<TestType> a;
      PlanTwin<TestType> b;
      a.build(8, true);
      b.build(8, true, 5, 3, forms_of(f));
      pool_lockstep<TestType>(a, b, pool, 1200, 730U + static_cast<unsigned>(P * 16 + static_cast<int>(f)),
                              0.08, [&wd] { wd.tick(); });
    }
    {
      INFO("two boards");
      PairTwin<TestType> a;
      PairTwin<TestType> b;
      a.build(8);
      b.build(8, {3, 2}, {4, 3});
      pool_lockstep<TestType>(a, b, pool, 1200, 950U + static_cast<unsigned>(P), 0.08, [&wd] { wd.tick(); });
    }
    pool.quiesce();
    std::uint64_t units = 0;
    for (int w = 1; w < P; ++w) units += pool.counts(w).units.load(std::memory_order_relaxed);
    WARN("split parts' job path with threads, P " << P << ": worker units " << units);
    CHECK(units > 0);
    add_worker_units(pool, by_workers);
  }
  check_workers_share(by_workers, kGroupKinds);
}

// ---------------------------------------------------------------------------------------------------
// The input log
// ---------------------------------------------------------------------------------------------------

// Claim: each staging call refuses as Cluster documents, staging nothing: invalid_argument for a
// sample outside 0-31 (an int that would wrap into one included) or before the last staged one, an
// index out of range (bank, its port, string, its interior port, group), and on a group's fast
// cluster; not_ready for a fast target on a group the cluster does not hold; out_of_memory when the
// log is full (Capacity::input_log) or carved empty (a participant bound of 0). A job refuses an input
// staged beyond its samples (invalid_argument, running nothing and keeping the log); drop_staged_inputs
// empties it. Method: the calls in turn on PlanScene's cluster, on one with a log of 6 entries, on one
// of bound 0, on a KeyChord's (its groups, its fast cluster), and on one whose group was only added.
TEMPLATE_TEST_CASE("the input log refuses as documented, staging nothing", "[cluster][job][inputs]", float,
                   double) {
  using Cl = bdsm::Cluster<TestType>;
  // The executor before the scene: the scene's cluster quiesces it as it goes (the asan build caught
  // the reverse order: the cluster's destructor read the executor gone before it).
  SerialExecutor serial;
  PlanScene<TestType> sc;
  sc.build(2);
  Cl& c = sc.cl();
  CHECK(c.input_log_capacity() > 0);
  CHECK(c.staged_inputs() == 0);
  CHECK(c.stage_bank_effort(-1, 0, 0, 1.0) == bdsm::Status::invalid_argument);
  CHECK(c.stage_bank_effort(32, 0, 0, 1.0) == bdsm::Status::invalid_argument);
  CHECK(c.stage_bank_effort(256 + 3, 0, 0, 1.0) == bdsm::Status::invalid_argument);  // no wrap into 3
  CHECK(c.stage_bank_effort(0, -1, 0, 1.0) == bdsm::Status::invalid_argument);
  CHECK(c.stage_bank_effort(0, 4, 0, 1.0) == bdsm::Status::invalid_argument);     // 4 banks
  CHECK(c.stage_bank_effort(0, 0, 6, 1.0) == bdsm::Status::invalid_argument);     // the board's 6 ports
  CHECK(c.stage_bank_effort(0, 1, 2, 1.0) == bdsm::Status::invalid_argument);     // the bar's 2
  CHECK(c.stage_string_effort(0, 13, 0, 1.0) == bdsm::Status::invalid_argument);  // 13 strings
  CHECK(c.stage_string_effort(0, 0, 1, 1.0) == bdsm::Status::invalid_argument);   // one interior port
  CHECK(c.stage_string_effort(0, -1, 0, 1.0) == bdsm::Status::invalid_argument);
  CHECK(c.stage_fast_bank_effort(0, 0, 0, 0, 1.0) == bdsm::Status::invalid_argument);  // no group
  CHECK(c.stage_fast_string_effort(-1, 0, 0, 0, 1.0) == bdsm::Status::invalid_argument);
  CHECK(c.staged_inputs() == 0);
  // In sample order: a later sample, the same again, then an earlier one refused.
  REQUIRE(c.stage_bank_effort(5, 0, 1, 0.1) == bdsm::Status::ok);
  REQUIRE(c.stage_string_effort(5, 2, 0, 0.2) == bdsm::Status::ok);
  CHECK(c.stage_bank_effort(4, 0, 1, 0.1) == bdsm::Status::invalid_argument);
  CHECK(c.staged_inputs() == 2);
  // A job too short for the inputs: refused, nothing run, the log kept.
  REQUIRE(c.template bind_executor<SerialSync>(serial) == bdsm::Status::ok);
  const std::int64_t t0 = c.sample_time();
  const int n = left_in_tick(c);
  if (n > 5) {
    REQUIRE(serial.begin_block(1, 1) == bdsm::Status::ok);
    CHECK(c.template run_job<false>(5, 1) == bdsm::Status::invalid_argument);
    CHECK(c.sample_time() == t0);
    CHECK(c.staged_inputs() == 2);
    CHECK(c.template run_job<false>(6, 1) == bdsm::Status::ok);
    serial.end_block();
    CHECK(c.staged_inputs() == 0);
  }
  // drop_staged_inputs empties the log.
  REQUIRE(c.stage_bank_effort(0, 0, 0, 0.1) == bdsm::Status::ok);
  CHECK(c.drop_staged_inputs() == bdsm::Status::ok);
  CHECK(c.staged_inputs() == 0);
  // A full log: Capacity::input_log entries, then out_of_memory, nothing staged.
  {
    bdsmtest::OwnedBank<TestType> bank(4, 2, 48000.0);
    bdsmtest::plan::fill_bank(bank.bank, 90.0, 5.0, 0.1, 48000.0, 0.2);
    typename Cl::Capacity cap{
        .banks = 1, .strings = 0, .ports = 0, .junctions = 0, .contacts = 0, .terms = 0, .host_ports = 0};
    cap.input_log = 6;
    bdsmtest::OwnedCluster<TestType> oc(cap, 48000.0);
    REQUIRE(oc.cluster.add_bank(&bank.bank) == 0);
    REQUIRE(oc.cluster.prepare() == bdsm::Status::ok);
    CHECK(oc.cluster.input_log_capacity() == 6);
    for (int i = 0; i < 6; ++i) REQUIRE(oc.cluster.stage_bank_effort(i, 0, i % 2, 0.01) == bdsm::Status::ok);
    CHECK(oc.cluster.stage_bank_effort(6, 0, 0, 0.01) == bdsm::Status::out_of_memory);
    CHECK(oc.cluster.staged_inputs() == 6);
    // A participant bound of 0 carves no log.
    typename Cl::Capacity none = cap;
    none.max_participants = 0;
    bdsmtest::OwnedCluster<TestType> z(none, 48000.0);
    REQUIRE(z.cluster.add_bank(&bank.bank) == 0);
    CHECK(z.cluster.input_log_capacity() == 0);
    CHECK(z.cluster.stage_bank_effort(0, 0, 0, 0.01) == bdsm::Status::out_of_memory);
    CHECK(z.cluster.staged_inputs() == 0);
  }
  // A KeyChord: its groups' fast clusters through the host; the fast cluster itself refuses.
  ChordTwin<TestType> ch;
  ch.build(2);
  Cl& host = ch.cl();
  CHECK(host.stage_fast_bank_effort(0, 0, 0, 0, 0.1) == bdsm::Status::ok);
  CHECK(host.stage_fast_bank_effort(1, 0, 0, 0, 0.1) == bdsm::Status::ok);
  CHECK(host.stage_fast_bank_effort(2, 0, 0, 0, 0.1) == bdsm::Status::invalid_argument);  // two groups
  CHECK(host.stage_fast_bank_effort(0, 0, 1, 0, 0.1) == bdsm::Status::invalid_argument);  // one fast bank
  CHECK(host.stage_fast_bank_effort(0, 0, 0, 1, 0.1) == bdsm::Status::invalid_argument);  // one port
  CHECK(host.stage_fast_string_effort(0, 0, 3, 1, 0.1) == bdsm::Status::ok);  // 4 strings, 2 ports
  CHECK(host.stage_fast_string_effort(0, 0, 4, 0, 0.1) == bdsm::Status::invalid_argument);
  CHECK(host.stage_fast_string_effort(0, 0, 0, 2, 0.1) == bdsm::Status::invalid_argument);
  CHECK(host.staged_inputs() == 3);
  CHECK(ch.fast(0).stage_bank_effort(0, 0, 0, 0.1) == bdsm::Status::invalid_argument);  // a held fast cluster
  CHECK(ch.fast(0).staged_inputs() == 0);
  // A group added but not held yet (its host never prepared): its fast rows refuse as not held, whatever the
  // indices, the ones the fast cluster has and the ones it has not.
  {
    typename Cl::Capacity fc{
        .banks = 1, .strings = 0, .ports = 0, .junctions = 0, .contacts = 0, .terms = 0, .host_ports = 0};
    typename Cl::Capacity hc = fc;
    hc.banks = 0;
    hc.substep_groups = 1;
    bdsmtest::OwnedBank<TestType> hammer(1, 1, 96000.0);
    bdsmtest::OwnedCluster<TestType> fast(fc, 96000.0);
    REQUIRE(fast.cluster.add_bank(&hammer.bank) == 0);
    bdsm::HeapArena arena(bdsm::SubstepGroup<TestType>::required_bytes(4, 2));
    bdsm::SubstepGroup<TestType> group;
    REQUIRE(group.init(arena, &fast.cluster, 2, 4) == bdsm::Status::ok);
    bdsmtest::OwnedCluster<TestType> unprepared(hc, 48000.0);
    REQUIRE(unprepared.cluster.add_substep_group(&group) == 0);
    CHECK(unprepared.cluster.stage_fast_bank_effort(0, 0, 0, 0, 0.1) == bdsm::Status::not_ready);
    CHECK(unprepared.cluster.stage_fast_bank_effort(0, 0, 7, 0, 0.1) == bdsm::Status::not_ready);
    CHECK(unprepared.cluster.stage_fast_string_effort(0, 0, 0, 0, 0.1) == bdsm::Status::not_ready);
    CHECK(unprepared.cluster.staged_inputs() == 0);
  }
}

namespace {

/// A host with one sub-stepped group, small enough to take apart: a board (6 modes, 6 ports) whose first two
/// ports carry a string each, and the group's fast cluster at K = 2 with those strings and two rigid bodies.
/// Its fast cluster can be initialized again with fewer parts, on `second`.
template <class T>
struct SmallGroup {
  static constexpr double kFs = 48000.0;
  static constexpr int kK = 2;
  static constexpr int kModes = 6;  ///< each string's modes
  using Cl = bdsm::Cluster<T>;
  bdsmtest::OwnedBank<T> board{6, 6, kFs}, hammer{1, 1, kK * kFs}, weight{1, 1, kK * kFs};
  bdsm::HeapArena string_arena{std::size_t{32} << 10};  ///< the strings, string 1 twice
  bdsm::CBString<T> strings[2];
  bdsm::StaticArena<16384> second;  ///< the fast cluster's second arena, compared byte by byte
  bdsmtest::OwnedCluster<T> fast{capacity(2, 2), kK * kFs};
  bdsm::HeapArena group_arena{bdsm::SubstepGroup<T>::required_bytes(2 * kModes, 2)};
  bdsm::SubstepGroup<T> group;
  bdsmtest::OwnedCluster<T> host{typename Cl::Capacity{.banks = 2,
                                                       .strings = 2,
                                                       .ports = 0,
                                                       .junctions = 0,
                                                       .contacts = 0,
                                                       .terms = 0,
                                                       .host_ports = 6,
                                                       .substep_groups = 1},
                                 kFs};
  double m_bb = 0.0, k_bb = 0.0;  ///< string 0's boundary constants, to mend it

  static typename Cl::Capacity capacity(int banks, int strings) {
    return {.banks = banks,
            .strings = strings,
            .ports = 0,
            .junctions = 0,
            .contacts = 0,
            .terms = 0,
            .host_ports = 0};
  }
  /// The host prepared, the group held.
  void build() {
    bdsmtest::plan::fill_bank(board.bank, 80.0, 8.0, 0.3, kFs, 0.11);
    for (bdsmtest::OwnedBank<T>* b : {&hammer, &weight}) {
      bdsm::ModeCoeffs c;
      REQUIRE(bdsm::design_rigid_body(0.006, kK * kFs, c) == bdsm::Status::ok);
      b->bank.set_mode(0, c);
      b->bank.set_weight(0, 0, 1.0);
      b->bank.prepare();
    }
    for (int i = 0; i < 2; ++i) make_string(i, 2);
    m_bb = strings[0].boundary_mass();
    k_bb = strings[0].boundary_stiffness();
    add_parts(2);
    REQUIRE(group.init(group_arena, &fast.cluster, kK, 2 * kModes) == bdsm::Status::ok);
    REQUIRE(host.cluster.add_bank(&board.bank) == 0);
    REQUIRE(host.cluster.add_substep_group(&group) == 0);
    for (int i = 0; i < 2; ++i) REQUIRE(host.cluster.add_substep_string(0, i, 0, i) == i);
    REQUIRE(host.cluster.prepare() == bdsm::Status::ok);
    REQUIRE(fast.cluster.owned_by_host());
  }
  /// String i, initialized (again) with its first `interior` interior ports, of two.
  void make_string(int i, int interior) {
    const double pos[2] = {0.12, 0.4};
    REQUIRE(strings[i].init(string_arena, kModes, interior, kK * kFs) == bdsm::Status::ok);
    REQUIRE(bdsm::configure_cb_string(strings[i], bdsmtest::plan::string_at(1500.0, kModes),
                                      std::span<const double>(pos, static_cast<std::size_t>(interior))) ==
            bdsm::Status::ok);
  }
  /// The fast cluster's parts: the first `banks` rigid bodies and both strings.
  void add_parts(int banks) {
    REQUIRE(fast.cluster.add_bank(&hammer.bank) == 0);
    if (banks > 1) REQUIRE(fast.cluster.add_bank(&weight.bank) == 1);
    for (int i = 0; i < 2; ++i) REQUIRE(fast.cluster.add_string(&strings[i]) == i);
  }
  /// A prepare() that fails: string 0's boundary impossible (Z < 0), so that the fast cluster's own
  /// prepare() refuses, and the host gives the group back.
  void fail() {
    strings[0].set_boundary(1e-9 * m_bb, k_bb);
    REQUIRE(host.cluster.prepare() == bdsm::Status::unstable);
    REQUIRE_FALSE(fast.cluster.owned_by_host());
  }
};

}  // namespace

// Claim: an effort staged on a sub-stepped group's fast cluster whose row is gone by its sample is dropped,
// and touches nothing: a failing prepare() gave the group back, and its client initialized the fast cluster
// again. So while the group is its client's, whatever parts the fast cluster has; while another host holds
// it, whose next step would take the effort; and, where a prepare() has taken it again, for a part or a port
// it no longer has (whose row the index checked at the staging would miss). The job itself only counts its
// samples (its host unprepared), so nothing else writes the fast cluster. Method: SmallGroup, efforts staged
// on its two rigid bodies and its second string while the host holds the group, a failing prepare(); then the
// fast cluster initialized for one body and one string; or with all its parts, taken by a second host; or
// for one body and both strings, the second with one interior port of its two, held again (the host then
// unprepared by a bank added); its arena's every byte compared before and after the job.
TEMPLATE_TEST_CASE("a staged effort whose fast row is gone by its sample is dropped",
                   "[cluster][job][inputs]", float, double) {
  using Scene = SmallGroup<TestType>;
  SerialExecutor serial;  // before the scene, whose host quiesces it as it goes
  auto sc = std::make_unique<Scene>();
  sc->build();
  bdsm::Cluster<TestType>& host = sc->host.cluster;
  bdsm::Cluster<TestType>& fast = sc->fast.cluster;
  REQUIRE(host.template bind_executor<SerialSync>(serial) == bdsm::Status::ok);
  REQUIRE(host.stage_fast_bank_effort(0, 0, 1, 0, 0.1) == bdsm::Status::ok);
  SECTION("the group given back") {
    REQUIRE(host.stage_fast_bank_effort(0, 1, 0, 0, 0.3) == bdsm::Status::ok);
    REQUIRE(host.stage_fast_string_effort(0, 1, 1, 0, 0.2) == bdsm::Status::ok);
    sc->fail();
    REQUIRE(fast.init(sc->second, Scene::capacity(1, 1), Scene::kK * Scene::kFs) == bdsm::Status::ok);
    REQUIRE(fast.add_bank(&sc->hammer.bank) == 0);  // the first body's row is there: no less its client's
  }
  // Another host, on a board of its own, for the section that has it take the group.
  bdsmtest::OwnedBank<TestType> board2(6, 6, Scene::kFs);
  bdsmtest::plan::fill_bank(board2.bank, 80.0, 8.0, 0.3, Scene::kFs, 0.11);
  bdsmtest::OwnedCluster<TestType> other({.banks = 1,
                                          .strings = 2,
                                          .ports = 0,
                                          .junctions = 0,
                                          .contacts = 0,
                                          .terms = 0,
                                          .host_ports = 6,
                                          .substep_groups = 1},
                                         Scene::kFs);
  SECTION("the group taken by another host") {
    REQUIRE(host.stage_fast_bank_effort(0, 1, 0, 0, 0.3) == bdsm::Status::ok);
    REQUIRE(host.stage_fast_string_effort(0, 1, 1, 0, 0.2) == bdsm::Status::ok);
    sc->fail();
    sc->strings[0].set_boundary(sc->m_bb, sc->k_bb);
    REQUIRE(fast.init(sc->second, Scene::capacity(2, 2), Scene::kK * Scene::kFs) == bdsm::Status::ok);
    sc->add_parts(2);
    REQUIRE(other.cluster.add_bank(&board2.bank) == 0);
    REQUIRE(other.cluster.add_substep_group(&sc->group) == 0);
    for (int i = 0; i < 2; ++i) REQUIRE(other.cluster.add_substep_string(0, i, 0, i) == i);
    REQUIRE(other.cluster.prepare() == bdsm::Status::ok);
    REQUIRE(sc->group.holder() == &other.cluster);
  }
  SECTION("the group held again, its fast cluster smaller") {
    REQUIRE(host.stage_fast_string_effort(0, 1, 1, 1, 0.2) == bdsm::Status::ok);
    sc->fail();
    sc->strings[0].set_boundary(sc->m_bb, sc->k_bb);
    sc->make_string(1, 1);
    REQUIRE(fast.init(sc->second, Scene::capacity(1, 2), Scene::kK * Scene::kFs) == bdsm::Status::ok);
    sc->add_parts(1);
    REQUIRE(host.prepare() == bdsm::Status::ok);
    REQUIRE(fast.owned_by_host());
    REQUIRE(host.add_bank(&sc->weight.bank) == 1);  // unprepared, the group still held
    REQUIRE_FALSE(host.prepared());
  }
  CHECK(host.staged_inputs() > 0);
  std::vector<unsigned char> before(sizeof sc->second);
  std::memcpy(before.data(), &sc->second, sizeof sc->second);
  const std::int64_t t0 = host.sample_time();
  REQUIRE(serial.begin_block(1, 1) == bdsm::Status::ok);
  CHECK(host.template run_job<false>(4, 1) == bdsm::Status::ok);
  serial.end_block();
  CHECK(host.sample_time() == t0 + 4);
  CHECK(host.staged_inputs() == 0);
  CHECK(std::memcmp(before.data(), &sc->second, sizeof sc->second) == 0);
}

// Claim: an effort staged on one of the host's own rows that is gone by its sample is dropped too: between
// the staging and the job a client may initialize a bank or a string again with fewer ports. Added, it would
// wait in a row that nothing reads or clears, and act once the part has that port again. Method: a board of
// three ports with a string of two interior ports, an effort staged on the last of each and one on a port
// that stays; both parts initialized again without those ports; a job on the host unprepared (a bank added),
// which counts its samples and leaves the rows as the inputs left them: the two rows that are gone hold exact
// zeros, the third its effort, which moves the board at the first step once the host is prepared.
TEMPLATE_TEST_CASE("a staged effort whose host row is gone by its sample is dropped",
                   "[cluster][job][inputs]", float, double) {
  constexpr double kFs = 48000.0;
  constexpr int kModes = 6;
  SerialExecutor serial;                         // before the host, which quiesces it as it goes
  bdsm::HeapArena parts(std::size_t{64} << 10);  // both parts, twice
  bdsm::ModalBank<TestType> board;
  bdsm::CBString<TestType> string;
  const auto make = [&](int ports, int interior) {
    REQUIRE(board.init(parts, kModes, ports, kFs) == bdsm::Status::ok);
    bdsmtest::plan::fill_bank(board, 80.0, 8.0, 0.3, kFs, 0.11);
    const double pos[2] = {0.12, 0.4};
    REQUIRE(string.init(parts, kModes, interior, kFs) == bdsm::Status::ok);
    REQUIRE(bdsm::configure_cb_string(string, bdsmtest::plan::string_at(1500.0, kModes),
                                      std::span<const double>(pos, static_cast<std::size_t>(interior))) ==
            bdsm::Status::ok);
  };
  make(3, 2);
  bdsmtest::OwnedBank<TestType> spare{1, 1, kFs};
  bdsmtest::plan::fill_bank(spare.bank, 80.0, 8.0, 0.3, kFs, 0.11);
  bdsmtest::OwnedCluster<TestType> owned(
      {.banks = 2, .strings = 1, .ports = 0, .junctions = 0, .contacts = 0, .terms = 0, .host_ports = 1},
      kFs);
  bdsm::Cluster<TestType>& host = owned.cluster;
  REQUIRE(host.add_bank(&board) == 0);
  REQUIRE(host.add_string(&string, 0, 0, 1.0) == 0);
  REQUIRE(host.prepare() == bdsm::Status::ok);
  REQUIRE(host.template bind_executor<SerialSync>(serial) == bdsm::Status::ok);
  REQUIRE(host.stage_bank_effort(1, 0, 2, 0.7) == bdsm::Status::ok);
  REQUIRE(host.stage_string_effort(1, 0, 1, 0.2) == bdsm::Status::ok);
  REQUIRE(host.stage_bank_effort(1, 0, 1, 0.4) == bdsm::Status::ok);
  make(2, 1);
  REQUIRE(host.add_bank(&spare.bank) == 1);
  REQUIRE_FALSE(host.prepared());
  REQUIRE(serial.begin_block(1, 1) == bdsm::Status::ok);
  CHECK(host.template run_job<false>(4, 1) == bdsm::Status::ok);
  serial.end_block();
  CHECK(host.staged_inputs() == 0);
  CHECK(std::bit_cast<std::uint64_t>(ClusterTestAccess::bank_ext(host, 0, 2)) == 0);
  CHECK(std::bit_cast<std::uint64_t>(ClusterTestAccess::str_ext(host, 0, 1)) == 0);
  CHECK(ClusterTestAccess::bank_ext(host, 0, 1) == 0.4);
  REQUIRE(host.prepare() == bdsm::Status::ok);
  CHECK(host.energy() == 0.0);
  host.step();
  CHECK(host.energy() > 0.0);
}

// Claim: staged inputs land as the per-step calls land them, exactly: a NaN effort (and the NaNs it
// spreads), -0.0, and several efforts on one row in one sample summed in the order staged; on an
// unprepared cluster too, where the rows accumulate until a step runs. Method: twins, one fed by the
// per-step calls before each step, the other by the log in jobs of 8 samples; every job compared by
// records, bit patterns (a NaN of the same bits equals itself).
TEMPLATE_TEST_CASE("staged inputs land as the per-step calls: NaN, -0.0, order within a sample",
                   "[cluster][job][inputs]", float, double) {
  SerialExecutor serial;
  PlanTwin<TestType> a;
  PlanTwin<TestType> b;
  a.build(2, false);
  b.build(2, false);
  bind<TestType, SerialSync>(b.cl(), serial);
  const bdsm::t21::Recorder<TestType> ra(a.parts);
  const bdsm::t21::Recorder<TestType> rb(b.parts);
  const double nan = std::numeric_limits<double>::quiet_NaN();
  // Per job: (offset, bank or string, index, port, value), in staging order.
  struct In {
    int offset;
    bool bank;
    int index;
    int port;
    double value;
  };
  const std::vector<std::vector<In>> jobs = {
      {{0, true, 0, 2, 0.3}, {0, true, 0, 2, -0.3}, {0, true, 0, 2, 1e-17}, {3, false, 5, 0, -0.0}},
      {{1, false, 1, 0, 0.25}, {1, false, 1, 0, 1e-18}, {1, false, 1, 0, -0.25}, {7, true, 1, 1, 0.01}},
      {{2, true, 3, 0, -0.0}, {2, true, 3, 0, -0.0}, {4, false, 9, 0, 0.125}},
      {{6, false, 11, 0, nan}},  // a NaN on the rowless per-bank string: it spreads into its own state
      {{0, true, 2, 0, 0.5}},
  };
  for (std::size_t j = 0; j < jobs.size(); ++j) {
    INFO("job " << j);
    const int n = std::min(8, left_in_tick(b.cl()));
    for (const In& x : jobs[j]) {
      if (x.offset >= n) continue;
      REQUIRE((x.bank ? b.cl().stage_bank_effort(x.offset, x.index, x.port, x.value)
                      : b.cl().stage_string_effort(x.offset, x.index, x.port, x.value)) == bdsm::Status::ok);
    }
    for (int i = 0; i < n; ++i) {
      for (const In& x : jobs[j])
        if (x.offset == i) {
          if (x.bank)
            a.cl().external_bank_effort(x.index, x.port, x.value);
          else
            a.cl().external_string_effort(x.index, x.port, x.value);
        }
      a.cl().template step<true>();
    }
    REQUIRE(one_job(serial, b.cl(), n, 1, true) == bdsm::Status::ok);
    const std::string diff = compare_records(ra, rb, a.cl().sample_time() - 1, true);
    INFO(diff);
    REQUIRE(diff.empty());
  }
}

// ---------------------------------------------------------------------------------------------------
// The hooks and the unprepared cluster
// ---------------------------------------------------------------------------------------------------

namespace {

/// Hooks that note, at each call, the cluster's clock, its sleep tick's count (the prepared samples
/// since the last sleep decisions, ClusterTestAccess::tick) and its energy (and the call), into fixed
/// arrays; and optionally try the calls a hook must not make (run_job, staging, dropping), noting their
/// statuses.
template <class T>
struct NotingHooks {
  struct Note {
    int hook = -1;
    int sample = -1;
    std::int64_t clock = 0;
    int tick = 0;
    double energy = 0.0;
  };
  bdsm::Cluster<T>* c = nullptr;
  Note notes[3 * bdsm::kControlPeriod] = {};
  int n = 0;
  bool misuse = false;
  bdsm::Status nested_run = bdsm::Status::ok, nested_stage = bdsm::Status::ok, nested_drop = bdsm::Status::ok;
  void note(int hook, int sample) noexcept BDSM_NONBLOCKING {
    if (n < static_cast<int>(std::size(notes)))
      notes[n++] = Note{hook, sample, c->sample_time(), ClusterTestAccess::tick(*c), c->energy()};
  }
  template <bool Audit>
  void at_sample_begin(int sample) noexcept BDSM_NONBLOCKING {
    note(0, sample);
    if (misuse) {
      nested_run = c->template run_job<Audit>(1, 1);
      nested_stage = c->stage_bank_effort(31, 0, 0, 1.0);
      nested_drop = c->drop_staged_inputs();
    }
  }
  template <bool Audit>
  void after_tail(int sample) noexcept BDSM_NONBLOCKING {
    note(1, sample);
  }
  template <bool Audit>
  void at_sample_end(int sample) noexcept BDSM_NONBLOCKING {
    note(2, sample);
  }
};

}  // namespace

// Claim: the hooks run where an assembly's serial process() runs its per-sample work around step():
// at_sample_begin before anything of the sample (the clock, the sleep tick's count and the energy the
// reference shows before its step: a hook placed after X0's host update and clock would see the clock one
// sample on, on every sample, and on a tick sample whose update switches a dashpot the same energy, since c
// stores none), after_tail and then at_sample_end after the whole sample, the sleep tick included (the clock,
// the tick's count and the energy the reference shows after its step: a hook placed before the tick would
// see the count one behind, on every sample, and 31 where it wraps to 0), at every sample in order; and a
// hook's calls into run_job, the staging or drop_staged_inputs are refused (not_ready) without disturbing
// the job: the twins stay equal. PlanScene has no sub-stepped group, so this case cannot show that the
// hooks come after the sub-stepped keys' commit (A6's, before the tick); T21's Leg A shows it on its
// sub-stepped keys' scenes, whose catch reads the contact compressions the commit rewrites (a catch moved
// before the commit, the mutant table's M12a, is caught there). Method: PlanScene twins (dashpots switched
// at ticks), the reference's clock, tick count (ClusterTestAccess::tick) and energy noted around each
// step; jobs of up to 32 samples through the serial executor.
TEMPLATE_TEST_CASE("the hooks run before and after the whole sample; a hook's nested calls are refused",
                   "[cluster][job][hooks]", float, double) {
  NotingHooks<TestType> hooks;
  SerialExecutor serial;
  PlanTwin<TestType> a;
  PlanTwin<TestType> b;
  a.build(2, true);
  b.build(2, true);
  hooks.c = &b.cl();
  REQUIRE(b.cl().template bind_executor<SerialSync>(serial, &hooks) == bdsm::Status::ok);
  const bdsm::t21::Recorder<TestType> ra(a.parts);
  const bdsm::t21::Recorder<TestType> rb(b.parts);
  int ticks_with_update = 0;
  for (int j = 0; j < 40; ++j) {
    const std::int64_t k = a.cl().sample_time();
    if (j % 3 == 1) {  // a dashpot switched at the next tick, inside the job
      REQUIRE(a.cl().stage_string_update(PlanScene<TestType>::kDashed[j % 5]) == bdsm::Status::ok);
      REQUIRE(b.cl().stage_string_update(PlanScene<TestType>::kDashed[j % 5]) == bdsm::Status::ok);
    }
    if (k % bdsm::kControlPeriod == 0 && a.cl().staged_strings() > 0) ++ticks_with_update;
    const int n = left_in_tick(a.cl());
    const bool audit = (j & 1) != 0;
    hooks.misuse = j == 7;
    if (j == 7) REQUIRE(b.cl().stage_bank_effort(n - 1, 0, 0, 0.02) == bdsm::Status::ok);
    std::vector<std::int64_t> clock_before, clock_after;
    std::vector<int> tick_before, tick_after;
    std::vector<double> energy_before, energy_after;
    for (int i = 0; i < n; ++i) {
      if (j == 7 && i == n - 1) a.cl().external_bank_effort(0, 0, 0.02);
      clock_before.push_back(a.cl().sample_time());
      tick_before.push_back(ClusterTestAccess::tick(a.cl()));
      energy_before.push_back(a.cl().energy());
      if (audit)
        a.cl().template step<true>();
      else
        a.cl().template step<false>();
      clock_after.push_back(a.cl().sample_time());
      tick_after.push_back(ClusterTestAccess::tick(a.cl()));
      energy_after.push_back(a.cl().energy());
    }
    hooks.n = 0;
    REQUIRE(one_job(serial, b.cl(), n, 1, audit) == bdsm::Status::ok);
    INFO("job " << j << " at " << k);
    REQUIRE(hooks.n == 3 * n);
    for (int i = 0; i < 3 * n; ++i) {
      const auto& x = hooks.notes[i];
      const auto s = static_cast<std::size_t>(i / 3);
      CHECK(x.hook == i % 3);
      CHECK(x.sample == i / 3);
      CHECK(x.clock == (x.hook == 0 ? clock_before[s] : clock_after[s]));
      CHECK(x.tick == (x.hook == 0 ? tick_before[s] : tick_after[s]));
      CHECK(std::bit_cast<std::uint64_t>(x.energy) ==
            std::bit_cast<std::uint64_t>(x.hook == 0 ? energy_before[s] : energy_after[s]));
    }
    if (j == 7) {
      CHECK(hooks.nested_run == bdsm::Status::not_ready);
      CHECK(hooks.nested_stage == bdsm::Status::not_ready);
      CHECK(hooks.nested_drop == bdsm::Status::not_ready);
    }
    const std::string diff = compare_records(ra, rb, a.cl().sample_time() - 1, audit);
    INFO(diff);
    REQUIRE(diff.empty());
  }
  CHECK(ticks_with_update > 5);
}

// ---------------------------------------------------------------------------------------------------
// The trailing output unit
// ---------------------------------------------------------------------------------------------------

namespace {

/// An output path in small, as hooks with a trailing output unit (bdsm::TrailingJobHooks) over PlanScene's
/// cluster. The driver captures each sample at its end: the board's end flows, the clock and, audited,
/// the cluster's energy. The unit runs a one-pole filter over them in sample order, its state carried from
/// sample to sample and job to job, and writes each sample's output; after the job participant 0 folds
/// the job's outputs into a running sum. The reference calls the same members around its steps. It counts
/// what comes out of place: a trail out of order, one whose capture is not its sample's (the clock), an
/// after_job before the job's last trail.
template <class T>
struct OutputHooks {
  static constexpr int kPorts = 6;  ///< the board's
  /// One sample's capture, on granules of its own: the driver writes the next while the unit reads it.
  struct alignas(bdsm::rt::kSharingGranule) Capture {
    double flow[kPorts] = {};
    double energy = 0.0;
    std::int64_t clock = -1;
  };
  /// The unit's state (one participant per job; participant 0's between jobs).
  struct alignas(bdsm::rt::kSharingGranule) Unit {
    double state = 0.0;        ///< the filter's
    int next = 0;              ///< the job's sample it must see next
    int misplaced = 0;         ///< trails out of place
    std::thread::id ran_on{};  ///< the thread of the last trail (this_thread)
  };
  bdsm::Cluster<T>* c = nullptr;
  const bdsm::ModalBank<T>* board = nullptr;
  double* out = nullptr;     ///< the outputs, sample k of the run at out[k]
  std::int64_t first = 0;    ///< the running job's first sample in the run
  std::thread::id caller{};  ///< the thread that calls run_job
  Capture ring[bdsm::kControlPeriod];
  Unit unit;
  double sum = 0.0;        ///< participant 0's fold
  int jobs = 0;            ///< after_job calls
  int early = 0;           ///< of them, before the job's last trail
  int on_a_worker = 0;     ///< jobs whose last trail ran on another thread than the caller's
  int off_the_caller = 0;  ///< after_job calls on another thread than the caller's: must stay 0

  // std::this_thread::get_id() carries no annotation for -Wfunction-effects: the pools' escape for these
  // test hooks. (Not a thread_local's address: macOS allocates a thread's copy at its first use, and
  // RealtimeSanitizer stopped that calloc in the unit, 2026-12-21.)
  BDSM_POOLS_ESCAPE_BEGIN
  /// The calling thread (pthread_self(): no allocation, no system call).
  static std::thread::id this_thread() noexcept BDSM_NONBLOCKING { return std::this_thread::get_id(); }
  template <bool Audit>
  void at_sample_begin(int /*s*/) noexcept BDSM_NONBLOCKING {}
  template <bool Audit>
  void after_tail(int /*s*/) noexcept BDSM_NONBLOCKING {}
  template <bool Audit>
  void at_sample_end(int s) noexcept BDSM_NONBLOCKING {
    Capture& r = ring[s];
    for (int p = 0; p < kPorts; ++p) r.flow[p] = board->flow_end(p);
    r.energy = Audit ? c->energy() : 0.0;
    r.clock = c->sample_time();
  }
  template <bool Audit>
  void trail(int s) noexcept BDSM_NONBLOCKING {
    const Capture& r = ring[s];
    unit.misplaced += s == unit.next && r.clock == first + s + 1 ? 0 : 1;
    unit.next = s + 1;
    double x = 1e-3 * r.energy;
    for (const double f : r.flow) x += f;
    unit.state = 0.75 * unit.state + x;
    out[first + s] = unit.state;
    unit.ran_on = this_thread();
  }
  template <bool Audit>
  void after_job(int n) noexcept BDSM_NONBLOCKING {
    early += unit.next == n ? 0 : 1;
    unit.next = 0;
    for (int s = 0; s < n; ++s) sum = 0.5 * sum + out[first + s];
    ++jobs;
    on_a_worker += unit.ran_on == caller ? 0 : 1;
    off_the_caller += this_thread() == caller ? 0 : 1;
  }
  BDSM_POOLS_ESCAPE_END
};

/// PlanScene twins with the output path above, for `samples` samples: a stepped serially with the hooks'
/// members called around each step, b in jobs on ex (bound with Wait and its hooks) of random length
/// (never across a tick or an event), cap (1 .. max_cap) and Audit; the board split when asked. After
/// every job the outputs, the filter's state, the fold and the records (T21's) compared on bit patterns.
/// Returns b's hooks' counts of jobs whose trail ran on a worker.
template <class T, class Wait, class Tick>
int trailing_lockstep(bdsm::rt::Executor& ex, int max_cap, std::int64_t samples, unsigned seed, bool split,
                      Tick&& tick) {
  OutputHooks<T> ha, hb;  // before the twins: a cluster's end quiesces its executor
  std::vector<double> oa(static_cast<std::size_t>(samples), 0.0);
  std::vector<double> ob(static_cast<std::size_t>(samples), 0.0);
  PlanTwin<T> a, b;
  b.sc.set_trailing(true);
  a.build(8, true, split ? 3 : 1, split ? 4 : 1);
  b.build(8, true, split ? 3 : 1, split ? 4 : 1);
  for (auto [h, t, o] : {std::tuple{&ha, &a, &oa}, std::tuple{&hb, &b, &ob}}) {
    h->c = &t->cl();
    h->board = &t->sc.banks[0]->bank;
    h->out = o->data();
    h->caller = OutputHooks<T>::this_thread();
  }
  REQUIRE(b.cl().template bind_executor<Wait>(ex, &hb) == bdsm::Status::ok);
  const bdsm::t21::Recorder<T> ra(a.parts), rb(b.parts);
  std::mt19937 rng(seed);
  int jobs = 0;
  const auto steps = [&](int n, auto audit) {
    for (int s = 0; s < n; ++s) {
      a.cl().template step<decltype(audit)::value>();
      ha.template at_sample_end<decltype(audit)::value>(s);
      ha.template trail<decltype(audit)::value>(s);
    }
    ha.template after_job<decltype(audit)::value>(n);
  };
  for (std::int64_t k = 0; k < samples; ++jobs) {
    tick();
    a.events(k);
    b.events(k);
    int n = 1 + static_cast<int>(rng() % static_cast<unsigned>(left_in_tick(b.cl())));
    for (int i = 1; i < n; ++i)
      if (PlanTwin<T>::event_at(k + i)) n = i;
    n = static_cast<int>(std::min<std::int64_t>(n, samples - k));
    const int cap = 1 + static_cast<int>(rng() % static_cast<unsigned>(max_cap));
    const bool audit = (rng() & 1U) != 0;
    ha.first = hb.first = k;
    if (audit)
      steps(n, std::true_type{});
    else
      steps(n, std::false_type{});
    REQUIRE(one_job(ex, b.cl(), n, cap, audit) == bdsm::Status::ok);
    INFO("job " << jobs << " at " << k << ", " << n << " samples, cap " << cap << ", audit " << audit);
    REQUIRE(std::memcmp(oa.data() + k, ob.data() + k, static_cast<std::size_t>(n) * sizeof(double)) == 0);
    REQUIRE(std::bit_cast<std::uint64_t>(ha.unit.state) == std::bit_cast<std::uint64_t>(hb.unit.state));
    REQUIRE(std::bit_cast<std::uint64_t>(ha.sum) == std::bit_cast<std::uint64_t>(hb.sum));
    REQUIRE(hb.unit.misplaced == 0);
    REQUIRE(hb.early == 0);
    REQUIRE(hb.off_the_caller == 0);
    const std::string diff = compare_records(ra, rb, k + n - 1, audit);
    INFO(diff);
    REQUIRE(diff.empty());
    k += n;
  }
  CHECK(hb.jobs == jobs);
  CHECK(hb.sum != 0.0);
  return hb.on_a_worker;
}

}  // namespace

// Claim: a job with a trailing output unit (Capacity::trailing_units 1, hooks with a trail) gives the
// serial loop's bits, the outputs' and the outputs' own state's included: each sample's trail runs once,
// in sample order, on that sample's capture, and after_job runs on the caller once the job's last trail
// has; the cluster's own bits stay step()'s. Through the serial executor with SerialSync and with
// SpinWait (the trails after the driver's last sample) and one of 8 whose workers never come (the caller
// takes the unit itself at the job's end), PlanScene's board whole and split into ranges. Method:
// trailing_lockstep() over 1,500 samples. Exact bits, no tolerance.
TEMPLATE_TEST_CASE("the trailing output unit gives the serial loop's outputs, serial executors",
                   "[cluster][job][trailing]", float, double) {
  const auto none = [] {};
  for (int mode = 0; mode < 6; ++mode) {
    INFO("mode " << mode);
    SerialExecutor serial;
    LoneExecutor lone(8);
    const bool split = mode % 2 == 1;
    const unsigned seed = 500U + static_cast<unsigned>(mode);
    int on_a_worker = -1;
    if (mode / 2 == 0)
      on_a_worker = trailing_lockstep<TestType, SerialSync>(serial, 1, 1500, seed, split, none);
    else if (mode / 2 == 1)
      on_a_worker = trailing_lockstep<TestType, SpinWait>(serial, 1, 1500, seed, split, none);
    else
      on_a_worker = trailing_lockstep<TestType, SpinWait>(lone, 8, 1500, seed, split, none);
    CHECK(on_a_worker == 0);
  }
}

// Claim: the same with the test pool's threads, P = 2 .. max_twin_p() (8, or 4 under ThreadSanitizer;
// never above the cores), a worker taking the unit and trailing the driver through its captures: with
// every seeded control (workers late, absent, delayed, a perturbed claim order, the straggler), with one
// worker inside a job at a time, and with every worker held until the caller has left (caller_first: the
// caller takes the unit itself, so it cannot wait on a worker that has not come: no hang); some job's
// unit ran on a worker, none under caller_first. No race (ThreadSanitizer, in the tsan label), no hang
// (the watchdog). Method: trailing_lockstep() over 900 samples per P and mode.
TEMPLATE_TEST_CASE("the trailing output unit gives the serial loop's outputs with the test pool's threads",
                   "[cluster][job][trailing][tsan]", float, double) {
  using Pool = bdsmtest::pool::TestPool<bdsmtest::pool::HookedSpinWait>;
  using bdsmtest::pool::Serialize;
  const int max_p = max_twin_p();
  if (max_p < 2) SKIP("one core: no worker to run beside the caller");
  int on_workers = 0;
  for (int P = 2; P <= max_p; ++P)
    for (const Serialize mode : {Serialize::none, Serialize::workers, Serialize::caller_first}) {
      INFO("P " << P << ", serialization " << static_cast<int>(mode));
      typename Pool::Options o;
      o.workers = P - 1;
      o.controls = bdsmtest::pool::all_controls(40U + static_cast<std::uint64_t>(P), mode);
      Pool pool(o);
      bdsmtest::Watchdog wd("the trailing output unit with threads", [&pool](std::FILE* f) { pool.dump(f); });
      const int n = trailing_lockstep<TestType, typename Pool::Wait>(
          pool, P, 900, 600U + static_cast<unsigned>(P), P % 2 == 0, [&wd] { wd.tick(); });
      if (mode == Serialize::caller_first) CHECK(n == 0);
      on_workers += n;
    }
  WARN("the trailing output unit: " << on_workers << " jobs ran it on a worker");
  CHECK(on_workers > 0);
}

// Claim: a host update that fails at a tick inside a job (a commit hook leaving a string's Z < 0)
// leaves the cluster unprepared from that sample on, as step() does, and the job then does at each
// sample what step() does there: the clock moves, the staged inputs land in their rows (accumulating:
// no step clears them), an audited job zeroes the audit, no phase runs, and the hooks still run
// around every sample (at_sample_begin, after_tail, at_sample_end); a cluster never prepared runs its
// jobs alike. Prepared again (the string fixed), the twins step on alike, the accumulated efforts
// acting at the first step. Method: PlanScene twins (b in jobs through SerialSync, with noting hooks),
// stepped audited up to a tick (so that the audit an unprepared job must zero is not zero already),
// the failing hook staged on string 2, compared by records after every job; then a fresh cluster,
// never prepared.
TEMPLATE_TEST_CASE("an unprepared cluster's jobs do what step() does: the clock, the inputs, the hooks",
                   "[cluster][job][unprepared]", float, double) {
  NotingHooks<TestType> hooks;
  SerialExecutor serial;
  PlanTwin<TestType> a;
  PlanTwin<TestType> b;
  a.build(2, false);
  b.build(2, false);
  hooks.c = &b.cl();
  REQUIRE(b.cl().template bind_executor<SerialSync>(serial, &hooks) == bdsm::Status::ok);
  const bdsm::t21::Recorder<TestType> ra(a.parts);
  const bdsm::t21::Recorder<TestType> rb(b.parts);
  // Run to the sample before a tick, audited, then stage the failing commit on string 2 in both. The
  // audited run leaves an audit that is not zero, so that the first audited job below shows its
  // zeroing: after plain jobs alone the audit is zero already, and a job that skipped the zeroing
  // would pass (the checker's mutant D10, round 1).
  const int n0 = left_in_tick(a.cl());
  for (int i = 0; i < n0; ++i) a.cl().template step<true>();
  REQUIRE(one_job(serial, b.cl(), n0, 1, true) == bdsm::Status::ok);
  REQUIRE(b.cl().last_audit().dissipated != 0.0);
  REQUIRE(compare_records(ra, rb, a.cl().sample_time() - 1, true).empty());
  a.hook.mode[2] = b.hook.mode[2] = 2;
  REQUIRE(a.cl().stage_string_update(2) == bdsm::Status::ok);
  REQUIRE(b.cl().stage_string_update(2) == bdsm::Status::ok);
  for (int j = 0; j < 4; ++j) {
    INFO("job " << j);
    const int n = std::min(1 + (j * 11) % bdsm::kControlPeriod, left_in_tick(b.cl()));  // never across a tick
    const bool audit = j % 2 == 0;
    // Efforts on a bank row and a string row at two samples, accumulating while unprepared.
    const std::vector<int> at = n > 1 ? std::vector<int>{0, n - 1} : std::vector<int>{0};  // the samples
    for (const int i : at) {
      REQUIRE(b.cl().stage_bank_effort(i, 0, 1, 0.01 * (j + 1)) == bdsm::Status::ok);
      REQUIRE(b.cl().stage_string_effort(i, 12, 0, -0.02) == bdsm::Status::ok);
    }
    for (int i = 0; i < n; ++i) {
      if (i == 0 || i == n - 1) {
        a.cl().external_bank_effort(0, 1, 0.01 * (j + 1));
        a.cl().external_string_effort(12, 0, -0.02);
      }
      if (audit)
        a.cl().template step<true>();
      else
        a.cl().template step<false>();
    }
    hooks.n = 0;
    REQUIRE(one_job(serial, b.cl(), n, 1, audit) == bdsm::Status::ok);
    CHECK_FALSE(a.cl().prepared());
    CHECK_FALSE(b.cl().prepared());
    CHECK(hooks.n == 3 * n);
    CHECK(b.cl().sample_time() == a.cl().sample_time());
    if (audit) CHECK(b.cl().last_audit().dissipated == 0.0);
    const std::string diff = compare_records(ra, rb, a.cl().sample_time() - 1, audit);
    INFO(diff);
    REQUIRE(diff.empty());
  }
  // Fixed (the string configured again, as build() configured it) and prepared again: the twins step
  // on alike, the accumulated efforts acting at their first step.
  for (PlanTwin<TestType>* t : {&a, &b}) {
    t->hook.mode[2] = 0;
    const bdsmtest::plan::StringPlan& p = bdsmtest::plan::scene_strings()[2];
    const double pos[1] = {0.11 + 0.013 * 2.0};
    REQUIRE(bdsm::configure_cb_string(*t->sc.strings[2], bdsmtest::plan::string_at(p.f0, p.max_modes), pos) ==
            bdsm::Status::ok);
    REQUIRE(t->cl().prepare() == bdsm::Status::ok);
  }
  for (int j = 0; j < 20; ++j) {
    const int n = left_in_tick(a.cl());
    for (int i = 0; i < n; ++i) a.cl().template step<true>();
    REQUIRE(one_job(serial, b.cl(), n, 1, true) == bdsm::Status::ok);
    const std::string diff = compare_records(ra, rb, a.cl().sample_time() - 1, true);
    INFO("after the fix, job " << j << ": " << diff);
    REQUIRE(diff.empty());
  }
  // A cluster never prepared: its jobs advance the clock, add the inputs and run the hooks.
  {
    NotingHooks<TestType> h2;
    bdsmtest::OwnedBank<TestType> b1(4, 2, 48000.0), b2(4, 2, 48000.0);
    bdsmtest::plan::fill_bank(b1.bank, 90.0, 5.0, 0.1, 48000.0, 0.2);
    bdsmtest::plan::fill_bank(b2.bank, 90.0, 5.0, 0.1, 48000.0, 0.2);
    typename bdsm::Cluster<TestType>::Capacity cap{
        .banks = 1, .strings = 0, .ports = 0, .junctions = 0, .contacts = 0, .terms = 0, .host_ports = 0};
    bdsmtest::OwnedCluster<TestType> x(cap, 48000.0);
    bdsmtest::OwnedCluster<TestType> y(cap, 48000.0);
    REQUIRE(x.cluster.add_bank(&b1.bank) == 0);
    REQUIRE(y.cluster.add_bank(&b2.bank) == 0);
    h2.c = &y.cluster;
    REQUIRE(y.cluster.template bind_executor<SerialSync>(serial, &h2) == bdsm::Status::ok);
    REQUIRE(y.cluster.stage_bank_effort(3, 0, 1, 0.5) == bdsm::Status::ok);
    x.cluster.template step<true>();
    x.cluster.template step<true>();
    x.cluster.template step<true>();
    x.cluster.external_bank_effort(0, 1, 0.5);
    for (int i = 0; i < 2; ++i) x.cluster.template step<true>();
    REQUIRE(one_job(serial, y.cluster, 5, 1, true) == bdsm::Status::ok);
    CHECK(y.cluster.sample_time() == x.cluster.sample_time());
    CHECK(h2.n == 15);
    // The efforts wait in the row: both clusters, prepared now, step with them at their next sample.
    REQUIRE(x.cluster.prepare() == bdsm::Status::ok);
    REQUIRE(y.cluster.prepare() == bdsm::Status::ok);
    for (int i = 0; i < 27; ++i) x.cluster.template step<false>();
    REQUIRE(one_job(serial, y.cluster, 27, 1, false) == bdsm::Status::ok);
    for (int m = 0; m < 4; ++m) {
      CHECK(b1.bank.position(m) == b2.bank.position(m));
      CHECK(b1.bank.velocity(m) == b2.bank.velocity(m));
    }
    CHECK(b1.bank.velocity(0) != 0.0);
  }
}
