// The cluster's job path (core/include/pm/junctions/cluster_job.hpp: schedule S1's driver and row
// units, a split board's range units, the inputs staged for a job's samples, the hooks; ADR-0003 2.1,
// 4.3, 4.8, 5.2; the P3 plan, P3.3 and P3.4), Leg A's smoke test at a few participant counts. The full matrix
// (every T21 scene at P = 1-8, both precisions, flush-to-zero, every segmentation) is the check's,
// tests/cpp/t21; this file shows the job path's identity on three scenes built to reach every piece and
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
//     L0): R1's mode ranges and R1b's port ranges, the driver's part of the apply, B4a and B4b.
//   - BoardPair (cluster_job_fixture.hpp): two boards split at once, neither of them bank 0, so that a
//     range unit that took the wrong bank would show.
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
//   - Eight keys on one bridge segment (CapTwin), six of them sub-stepped, thrown again or let go at
//     random every seventh sample, so that groups start at a host solve and, in float, still miss at the
//     last solve a sample may take: the job knows which solve is the last (job_judge).
//   Executors: the serial executor with SerialSync and with SpinWait, one of 8 whose workers never
//   come (participant 0 claims every unit, in each cap's preferred order), and, in the tsan label, the
//   test pool's threads at P = 2 .. 8 (4 under ThreadSanitizer, as test_pool.hpp's max_spin_p says)
//   with the hooked spin policy and every seeded control (late, absent and delayed workers, a perturbed
//   claim order, the straggler).
// - The input log (the API tier): each refusal as documented, staging nothing; a job refused for an
//   input beyond its samples, the log kept; several efforts on one row in one sample, -0.0 and NaN
//   land as the per-step calls land them.
// - The hooks' places: at_sample_begin before the sample's host update and clock (the energy, the
//   clock and the sleep tick's count the reference shows before step()), after_tail and at_sample_end
//   after the sleep tick (those after step()), at every sample; calls from a hook into run_job or the
//   log refused. (That they come after the sub-stepped keys' commit is T21's Leg A's to show.)
// - The trailing output unit (ADR-0003 4.9; pm::TrailingJobHooks): an output path in small run behind the
//   driver, one participant per job, in sample order, on what the hooks captured, with the serial loop's
//   bits; after_job on the caller once the job's last trail has run; no hang when no worker comes or
//   when every worker comes after the caller has left.
// - The unprepared cluster: a host update that fails at a tick inside a job leaves the cluster
//   unprepared, and the job then does at each sample what step() does (the clock, the inputs into
//   their rows, a zeroed audit) with the hooks around it, as its serial twin; prepared again, the
//   twins go on alike.
#include <algorithm>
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
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>

#include "pm/assemblies/key_chord.hpp"
#include "pm/assemblies/piano_tables.hpp"
#include "pm/config.hpp"
#include "pm/junctions/cluster.hpp"
#include "pm/junctions/job_plan.hpp"
#include "pm/pools/escape.hpp"
#include "pm/rt/arena.hpp"
#include "pm/rt/denormal.hpp"
#include "pm/rt/executor.hpp"
#include "pm/rt/job.hpp"
#include "pm/rt/sync.hpp"

#include "cluster_job_fixture.hpp"
#include "job_fixture.hpp"
#include "t21/records.hpp"
#include "test_pool.hpp"
#include "watchdog.hpp"

namespace {

using pm::ClusterTestAccess;
using pm::rt::SerialExecutor;
using pm::rt::SerialSync;
using pm::rt::SpinWait;
using pmtest::job::LoneExecutor;
using pmtest::plan::PlanScene;

// ---------------------------------------------------------------------------------------------------
// Jobs, efforts and records
// ---------------------------------------------------------------------------------------------------

/// One job of n samples on executor ex, in a block of its own (cap participants).
template <class T>
pm::Status one_job(pm::rt::Executor& ex, pm::Cluster<T>& c, int n, int cap, bool audit) {
  static std::uint64_t block = 0;
  REQUIRE(ex.begin_block(++block, cap <= ex.max_participants() ? cap : 1) == pm::Status::ok);
  const pm::Status st = audit ? c.template run_job<true>(n, cap) : c.template run_job<false>(n, cap);
  ex.end_block();
  return st;
}

/// Samples left before the cluster's next control tick.
template <class T>
int left_in_tick(const pm::Cluster<T>& c) {
  const auto t = static_cast<std::uint64_t>(c.sample_time());
  return pm::kControlPeriod - static_cast<int>(t % pm::kControlPeriod);
}

/// A known effort of one sample: on a row of the host (a bank's port, a string's interior port) or of
/// a sub-stepped group's fast cluster (group >= 0), value [N].
struct Effort {
  std::int64_t sample = 0;
  pm::JobInputTarget target = pm::JobInputTarget::bank;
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
void rows_of(const pm::Cluster<T>& c, std::vector<int>& banks, std::vector<int>& strings) {
  banks.clear();
  strings.clear();
  for (int b = 0; b < ClusterTestAccess::banks(c); ++b)
    banks.push_back(ClusterTestAccess::bank(c, b)->ports());
  for (int s = 0; s < ClusterTestAccess::strings(c); ++s)
    strings.push_back(ClusterTestAccess::string(c, s)->interior_ports());
}

/// The reference's per-step call for effort e, before the step of its sample.
template <class T, class Fast>
void apply_effort(pm::Cluster<T>& host, Fast&& fast, const Effort& e) {
  switch (e.target) {
    case pm::JobInputTarget::bank:
      host.external_bank_effort(e.index, e.port, e.value);
      break;
    case pm::JobInputTarget::string:
      host.external_string_effort(e.index, e.port, e.value);
      break;
    case pm::JobInputTarget::fast_bank:
      fast(e.group).external_bank_effort(e.index, e.port, e.value);
      break;
    case pm::JobInputTarget::fast_string:
      fast(e.group).external_string_effort(e.index, e.port, e.value);
      break;
  }
}

/// The candidate's staging of effort e for the job's sample `offset`.
template <class T>
pm::Status stage_effort(pm::Cluster<T>& host, const Effort& e, int offset) {
  switch (e.target) {
    case pm::JobInputTarget::bank:
      return host.stage_bank_effort(offset, e.index, e.port, e.value);
    case pm::JobInputTarget::string:
      return host.stage_string_effort(offset, e.index, e.port, e.value);
    case pm::JobInputTarget::fast_bank:
      return host.stage_fast_bank_effort(e.group, offset, e.index, e.port, e.value);
    case pm::JobInputTarget::fast_string:
      return host.stage_fast_string_effort(e.group, offset, e.index, e.port, e.value);
  }
  return pm::Status::invalid_argument;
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
    e.target = static_cast<pm::JobInputTarget>(kind);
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
std::string compare_records(const pm::t21::Recorder<T>& ra, const pm::t21::Recorder<T>& rb, std::int64_t k,
                            bool audit) {
  std::vector<std::uint64_t> sa(ra.slot_words(), 0);
  std::vector<std::uint64_t> sb(rb.slot_words(), 0);
  ra.fill_begin(sa, k, audit);
  ra.fill_end(sa, k, audit);
  rb.fill_begin(sb, k, audit);
  rb.fill_end(sb, k, audit);
  pm::t21::Comparison c;
  pm::t21::compare_slot(ra, sa, sb, c);
  if (c.structure_errors > 0) return std::string("records that do not line up: ") + c.structure;
  if (c.differing_words > 0) return pm::t21::describe(c.first);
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
  static void commit(void* ctx, int s) noexcept PM_NONBLOCKING {
    auto* self = static_cast<PlanHook*>(ctx);
    pm::CBString<T>& st = *self->scene->strings.data()[static_cast<std::size_t>(s)];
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
  pm::t21::Parts<T> parts;
  int loaded = 0;       ///< jobs that began with the string-row junction carrying a force (coverage)
  int slot_loaded = 0;  ///< jobs that began with all three of the plate's junctions carrying one (coverage)
  /// The scene with participant bound `bound`, its dashpots engaged when asked, its board split into
  /// split_modes x split_ports ranges (PlanScene::set_split; 1 x 1: not split).
  void build(int bound, bool dashpots, int split_modes = 1, int split_ports = 1) {
    sc.set_split(split_modes, split_ports);
    sc.build(bound, true, 0, dashpots);
    hook.scene = &sc;
    for (const int s : PlanScene<T>::kDashed) hook.mode[s] = 1;
    sc.cl().set_string_commit_hook(&PlanHook<T>::commit, &hook);
    parts.clusters = {&sc.cl()};
    for (const auto& b : sc.banks) parts.banks.push_back(&b->bank);
    for (const auto& s : sc.strings) parts.strings.push_back(s.get());
  }
  pm::Cluster<T>& cl() { return sc.cl(); }
  pm::Cluster<T>& fast(int) { return sc.cl(); }  // no groups
  /// After each of the reference's steps (lockstep()): nothing to watch here.
  void stepped(bool /*audited*/) {}
  /// The between-job events of sample k: the hammer struck again; a dashpot switched or a string's
  /// impedance moved, committed at the next tick (inside a job). Also counts the jobs that start with
  /// the string-row junction loaded (its last force non-zero, so the e_S scattered onto board p0 is),
  /// and those that start with all three of the plate's junctions loaded (so the plate's slot takes
  /// the sum of three non-zero efforts, whose order is the scatter's).
  void events(std::int64_t k) {
    if (cl().junction_force(sc.string_row_junction) != 0.0) ++loaded;
    if (std::all_of(std::begin(sc.plate_junctions), std::end(sc.plate_junctions),
                    [this](int j) { return cl().junction_force(j) != 0.0; }))
      ++slot_loaded;
    if (k == 1100 || k == 2300) sc.strike(k == 1100 ? 3.5 : 1.8);
    if (k % 300 == 7)
      REQUIRE(cl().stage_string_update(PlanScene<T>::kDashed[(k / 300) % 5]) == pm::Status::ok);
    if (k % 410 == 5) {
      const int s = static_cast<int>((k / 410) % 13);
      if (s != 1 && s != 4 && s != 8 && s != 9 && s != 11)
        REQUIRE(cl().set_string_impedance(s, sc.strings[static_cast<std::size_t>(s)]->Z() * 1.003) ==
                pm::Status::ok);
    }
  }
  [[nodiscard]] static bool event_at(std::int64_t k) {
    return k == 1100 || k == 2300 || k % 300 == 7 || k % 410 == 5;
  }
};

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
  std::unique_ptr<pm::HeapArena> arena;
  std::unique_ptr<pm::KeyChord<T>> chord;
  std::vector<int> group_key;  ///< the key of each sub-stepped group, in group order
  pm::t21::Parts<T> parts;
  Misses misses = Misses::none;     ///< the solves that miss (above)
  std::uint64_t failures_seen = 0;  ///< the cluster's Newton failures after the last step (stepped())
  /// Samples of the reference whose host solve failed and was solved again for a group's pass
  /// (substep_last_solves() > 1): the samples where the kept failure count is read (coverage).
  int failed_with_passes = 0;
  int group_failed_alone = 0;      ///< samples in which a group failed and the host's solve held (coverage)
  int group_failed_with_host = 0;  ///< samples in which a group and the host's solve failed (coverage)
  int groups_failed_together = 0;  ///< samples in which both groups failed (coverage)
  pm::ModalBank<T>* hammer = nullptr;  ///< key 84's, the cluster's bank 1
  bool was_asleep = false;             ///< it slept after the last step
  int slept_audited = 0;               ///< audited samples whose tick put it to sleep (coverage)
  /// The chord, its cluster's participant bound `bound`, the solves of `miss` missing (above).
  void build(int bound, Misses miss = Misses::none) {
    misses = miss;
    pm::KeyChordSpec cs;
    cs.keys = 3;
    const int notes[3] = {84, 96, 103};
    const int ks[3] = {0, 3, 2};
    for (int k = 0; k < 3; ++k) {
      cs.key[k] = pm::default_piano_key(notes[k], cs.fs);
      cs.key[k].unison = miss == Misses::all || (miss == Misses::host && k == 0) ? 1 : 2;
      cs.key[k].substeps = ks[k];
      if (ks[k] > 0) group_key.push_back(k);
    }
    cs.max_participants = bound;
    arena = std::make_unique<pm::HeapArena>(pm::KeyChord<T>::required_bytes(cs));
    chord = std::make_unique<pm::KeyChord<T>>();
    REQUIRE(chord->init(*arena, cs) == pm::Status::ok);
    if (miss != Misses::none) chord->cluster().set_scalar_iteration_limit(1);
    if (miss == Misses::all)
      for (const int k : group_key) chord->contact_cluster(k).set_scalar_iteration_limit(1);
    hammer = ClusterTestAccess::mutable_bank(chord->cluster(), 1);
    REQUIRE(hammer->modes() == 1);
    REQUIRE(hammer->ports() == 1);
    REQUIRE(hammer->set_sleep(1.0, 0.001) == pm::Status::ok);  // 1 J, above any flight's; two ticks' hold
    REQUIRE(hammer->set_quiet_effort(0, 0.2) == pm::Status::ok);
    parts.chords = {chord.get()};
  }
  pm::Cluster<T>& cl() { return chord->cluster(); }
  pm::Cluster<T>& fast(int g) { return chord->contact_cluster(group_key[static_cast<std::size_t>(g)]); }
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

/// A twin of the solve cap's lockstep: eight keys on segment 14 of the stand-in's bridge, C8, B7, A7, F#7,
/// E7 and C#7 sub-stepped at K = 3, 5, 4, 2, 8 and 2, A6 and G6 at the host rate, their felts' lambda 1 s/m;
/// every seventh sample a random key is thrown at 1-61 m/s or its contacts' compressions are set at random
/// (a restrike in contact, a sudden release), as test_substep_review.cpp's restrikes_and_releases does with
/// the serial step. So the solved flow departs from the extrapolated one, groups start at a host solve,
/// and in float some still miss at the P_max-th solve with runs to spare: only the job's own count of
/// solves (job_judge's last_solve) then stops their next run.
template <class T>
struct CapTwin {
  std::unique_ptr<pm::HeapArena> arena;
  std::unique_ptr<pm::KeyChord<T>> chord;
  pm::t21::Parts<T> parts;
  std::mt19937 rng{3};  ///< the events' draws: both twins make the same
  int capped = 0;  ///< samples whose P_max-th solve left a group with runs to spare unaccepted (coverage)
  /// The chord, its cluster's participant bound `bound`.
  void build(int bound) {
    const int notes[8] = {108, 107, 105, 102, 100, 97, 93, 91};
    const int ks[8] = {3, 5, 4, 2, 8, 2, 0, 0};
    pm::KeyChordSpec cs;
    cs.keys = 8;
    for (int k = 0; k < 8; ++k) {
      cs.key[k] = pm::default_piano_key(notes[k], cs.fs);
      cs.key[k].substeps = ks[k];
      cs.key[k].hammer.felt_lambda_s_m = 1.0;
      cs.segment[k] = 14;
    }
    cs.max_participants = bound;
    arena = std::make_unique<pm::HeapArena>(pm::KeyChord<T>::required_bytes(cs));
    chord = std::make_unique<pm::KeyChord<T>>();
    REQUIRE(chord->init(*arena, cs) == pm::Status::ok);
    parts.chords = {chord.get()};
  }
  pm::Cluster<T>& cl() { return chord->cluster(); }
  pm::Cluster<T>& fast(int g) { return chord->contact_cluster(g); }  // keys 0-5 are the groups, in order
  /// After each of the reference's steps (lockstep()): counts the samples the cap decides.
  void stepped(bool /*audited*/) {
    if (cl().substep_last_solves() != pm::SubstepGroup<T>::kMaxPasses) return;
    for (int g = 0; g < cl().substep_groups(); ++g) {
      const pm::SubstepGroup<T>& x = cl().substep_group(g);
      if (x.last_active() && x.last_failed() && x.last_runs() < pm::SubstepGroup<T>::kMaxPasses) {
        ++capped;
        return;
      }
    }
  }
  /// Every seventh sample, a random key thrown, or its contacts' compressions set.
  void events(std::int64_t k) {
    if (!event_at(k)) return;
    const auto u = [this] { return static_cast<double>(rng() >> 8U) * 0x1.0p-24; };
    const int key = static_cast<int>(u() * 8.0) % 8;
    if (u() < 0.5) {
      REQUIRE(chord->strike(key, 1.0 + 60.0 * u()));
    } else {
      for (int i = 0; i < chord->spec().key[key].unison; ++i)
        chord->contact_cluster(key).set_contact_compression(chord->contact_id(key, i), (u() - 0.7) * 2e-4);
    }
  }
  [[nodiscard]] static bool event_at(std::int64_t k) { return k % 7 == 0; }
};

/// A twin of the two boards' lockstep: BoardPair, its hammer struck again while the boards ring.
template <class T>
struct PairTwin {
  pmtest::plan::BoardPair<T> sc;
  pm::t21::Parts<T> parts;
  int coupled = 0;  ///< jobs that began with the spring between the boards carrying a force (coverage)
  /// The scene with participant bound `bound`, the boards split as asked (BoardPair::build).
  void build(int bound, std::pair<int, int> a = {1, 1}, std::pair<int, int> b = {1, 1}) {
    sc.build(bound, a, b);
    parts.clusters = {&sc.cl()};
    for (const auto& x : sc.banks) parts.banks.push_back(&x->bank);
    for (const auto& x : sc.strings) parts.strings.push_back(x.get());
  }
  pm::Cluster<T>& cl() { return sc.cl(); }
  pm::Cluster<T>& fast(int) { return sc.cl(); }  // no groups
  /// After each of the reference's steps (lockstep()): nothing to watch here.
  void stepped(bool /*audited*/) {}
  /// The hammer struck again at 700; counts the jobs that start with the boards coupled by a force.
  void events(std::int64_t k) {
    if (cl().junction_force(sc.spring) != 0.0) ++coupled;
    if (k == 700) sc.strike(3.0);
  }
  [[nodiscard]] static bool event_at(std::int64_t k) { return k == 700; }
};

/// What one lockstep run covered.
struct Covered {
  int jobs = 0;
  int audited = 0;
  int efforts = 0;
  int max_cap = 0;
  int one_sample_jobs = 0;
  int run_phase_jobs = 0;  ///< jobs whose last sample opened a phase for the sub-stepped groups' runs
};

/// Twins in lockstep (the file comment) for `samples` samples: a stepped serially, b in jobs on ex
/// (bound by the caller) with caps 1 .. max_cap; the efforts at `rate` per sample; every job compared
/// by records. After each of a's steps, a.stepped(audited) (the twin's own coverage counts). `tick` feeds
/// a watchdog.
template <class T, class Twin, class Tick>
Covered lockstep(Twin& a, Twin& b, pm::rt::Executor& ex, int max_cap, std::int64_t samples,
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
  const pm::t21::Recorder<T> ra(a.parts);
  const pm::t21::Recorder<T> rb(b.parts);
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
      if (Twin::event_at(k + i)) {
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
        apply_effort<T>(a.cl(), [&a](int g) -> pm::Cluster<T>& { return a.fast(g); }, efforts[e]);
      if (audit)
        a.cl().template step<true>();
      else
        a.cl().template step<false>();
      a.stepped(audit);
    }
    // b: the same efforts staged with their offsets, then one job.
    for (const Effort& x : efforts)
      REQUIRE(stage_effort(b.cl(), x, static_cast<int>(x.sample - k)) == pm::Status::ok);
    REQUIRE(b.cl().staged_inputs() == efforts.size());
    REQUIRE(one_job(ex, b.cl(), n, cap, audit) == pm::Status::ok);
    REQUIRE(b.cl().last_job_fault() == pm::Status::ok);
    REQUIRE(b.cl().staged_inputs() == 0);
    const std::string diff = compare_records(ra, rb, k + n - 1, audit);
    INFO("job at sample " << k << ", " << n << " samples, cap " << cap << ", audit " << audit << ", "
                          << efforts.size() << " efforts; " << diff);
    REQUIRE(diff.empty());
    ++cov.jobs;
    cov.audited += audit ? 1 : 0;
    cov.efforts += static_cast<int>(efforts.size());
    cov.max_cap = std::max(cov.max_cap, cap);
    cov.one_sample_jobs += n == 1 ? 1 : 0;
    cov.run_phase_jobs += ClusterTestAccess::job_run_phases(b.cl()) > 0 ? 1 : 0;
    k += n;
  }
  return cov;
}

/// Binds c to executor ex: SerialSync on the serial executor when sync, else the executor's policy.
template <class T, class Wait>
void bind(pm::Cluster<T>& c, pm::rt::Executor& ex) {
  REQUIRE(c.template bind_executor<Wait>(ex) == pm::Status::ok);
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
      pm::rt::Executor& ex = mode == 2 ? static_cast<pm::rt::Executor&>(lone) : serial;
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
// the driver when it runs one): a KeyChord's cluster with a
// host-rate key and two sub-stepped ones (K = 3 and 2), every key struck and two struck again while
// the others ring, efforts on the host's rows (the board, the hammers, the strings, the sub-stepped
// strings' host rows) and on the groups' fast clusters (a sub-stepped hammer's bank, its strings'
// interior ports: staged through the host, added before the groups begin); and the chord with solves
// that miss (ChordTwin's Misses): the host's, in samples where the groups' passes solve it again, so that
// the failure count the job keeps for the passes and the commit is read; and the groups' too, so that the
// sample's one failure is booked from the groups' books; the host-rate hammer sleeping between its throws,
// so that a tick's discarded energy follows the groups' books. Method: lockstep() over 2,400 samples through
// the serial executor (SerialSync, SpinWait) and one of 8 whose workers never come, float and double, each
// chord in turn. Coverage (measured 2026-12-21, every executor and both precisions), the host's solve
// missing: samples of the reference whose host failed and was solved again (96, of 149 Newton failures of
// the host; without misses none); the groups' too: samples in which a group failed alone (6), both did (31
// or 32) and one did with the host (85); in every run, jobs whose last sample opened a phase for the runs (6
// to 13 jobs), and over the runs, audited ticks that put the hammer to sleep (5 to 11 a run).
TEMPLATE_TEST_CASE("the job path gives the serial step's bits with sub-stepped keys, serial executors",
                   "[cluster][job]", float, double) {
  int slept_audited = 0;
  for (const Misses misses : {Misses::none, Misses::host, Misses::all})
    for (int mode = 0; mode < 3; ++mode) {
      INFO("misses " << static_cast<int>(misses) << ", mode " << mode);
      SerialExecutor serial;
      LoneExecutor lone(8);
      ChordTwin<TestType> a;
      ChordTwin<TestType> b;
      a.build(8, misses);
      b.build(8, misses);
      REQUIRE(a.cl().substep_groups() == 2);
      pm::rt::Executor& ex = mode == 2 ? static_cast<pm::rt::Executor&>(lone) : serial;
      if (mode == 0)
        bind<TestType, SerialSync>(b.cl(), serial);
      else
        bind<TestType, SpinWait>(b.cl(), ex);
      const Covered cov = lockstep<TestType>(
          a, b, ex, mode == 2 ? 8 : 1, 2400,
          71U + static_cast<unsigned>(mode) + 5U * static_cast<unsigned>(misses), 0.1, [] {});
      CHECK(cov.jobs > 80);
      CHECK(cov.efforts > 100);
      CHECK(cov.run_phase_jobs > 0);
      WARN("chord, misses " << static_cast<int>(misses) << ", mode " << mode << ": Newton failures "
                            << a.cl().newton_failures() << ", the host's in " << a.failed_with_passes
                            << " samples the groups' passes solved again; a group failed alone in "
                            << a.group_failed_alone << " samples, with the host in "
                            << a.group_failed_with_host << ", with the other in " << a.groups_failed_together
                            << "; at most " << a.cl().substep_max_solves() << " host solves a sample; "
                            << cov.run_phase_jobs << " of " << cov.jobs
                            << " jobs ended on a sample with a phase of runs; the hammer slept at "
                            << a.slept_audited << " audited ticks");
      slept_audited += a.slept_audited;
      if (misses != Misses::none) CHECK(a.failed_with_passes > 0);
      if (misses == Misses::all) {
        CHECK(a.group_failed_alone > 0);
        CHECK(a.group_failed_with_host > 0);
        CHECK(a.groups_failed_together > 0);
      }
    }
  CHECK(slept_audited > 0);
}

// Claim: the job path gives the serial step's bits where the cap on a sample's host solves decides: at the
// P_max-th solve no group runs again, however many runs it has left (ADR-0002 6.10), and the job's driver
// knows that solve from its own count. Eight keys on one segment, thrown again or let go at random every
// seventh sample (CapTwin), efforts on every row now and then. Method: lockstep() over 6,000 samples through
// the serial executor (SerialSync, SpinWait) and one of 8 whose workers never come, float and double. Exact
// bits. Coverage: in float, samples the cap decides (5, 8 and 7 in the three runs, measured 2026-12-21; none
// in double); in every run, jobs whose last sample opened a phase for the runs (555 to 574 of 2,400).
TEMPLATE_TEST_CASE("the job path gives the serial step's bits where the cap on host solves decides",
                   "[cluster][job]", float, double) {
  for (int mode = 0; mode < 3; ++mode) {
    INFO("mode " << mode);
    SerialExecutor serial;
    LoneExecutor lone(8);
    CapTwin<TestType> a;
    CapTwin<TestType> b;
    a.build(8);
    b.build(8);
    REQUIRE(a.cl().substep_groups() == 6);
    pm::rt::Executor& ex = mode == 2 ? static_cast<pm::rt::Executor&>(lone) : serial;
    if (mode == 0)
      bind<TestType, SerialSync>(b.cl(), serial);
    else
      bind<TestType, SpinWait>(b.cl(), ex);
    const Covered cov = lockstep<TestType>(a, b, ex, mode == 2 ? 8 : 1, 6000,
                                           1100U + static_cast<unsigned>(mode), 0.02, [] {});
    WARN("eight keys, mode " << mode << ": " << a.capped << " samples held at the cap, at most "
                             << a.cl().substep_max_solves() << " host solves a sample; " << cov.run_phase_jobs
                             << " of " << cov.jobs << " jobs ended on a sample with a phase of runs");
    CHECK(cov.run_phase_jobs > 0);
    if constexpr (std::is_same_v<TestType, float>) CHECK(a.capped > 0);
  }
}

// Claim: with the test pool's threads (participants 1 .. P - 1 claiming units beside the caller), the hooked
// spin policy and every seeded control on (workers late, absent, delayed inside units and before claims, a
// perturbed claim order, the straggler), and the caller under flush-to-zero (DenormalGuard) at odd P, which
// the workers take from it (rt/job.hpp's rule R9), the job path still gives the serial step's bits on
// PlanScene, on the chord, without misses and with each kind of them (ChordTwin's Misses), and on the eight
// keys (CapTwin), at P = 2 .. pmtest::pool::max_spin_p() (8, or 4 under ThreadSanitizer unless PM_P3_MAX_P
// says more; never above the cores) with a random cap per job; and the workers ran units, and, where they
// are made to miss, the host's solve failed in a sample its groups' passes solved again and the groups'
// failed. No race (ThreadSanitizer, in the tsan label), no hang (the watchdog). Method: lockstep() as above,
// 1,200 samples per scene and P, float and double.
TEMPLATE_TEST_CASE("the job path gives the serial step's bits with the test pool's threads",
                   "[cluster][job][tsan]", float, double) {
  using Pool = pmtest::pool::TestPool<pmtest::pool::HookedSpinWait>;
  const int max_p = pmtest::pool::max_spin_p();  // 4 under TSan, PM_P3_MAX_P = 8 under ci_local.sh tsan
  if (max_p < 2) SKIP("one core: no worker to run beside the caller");
  for (int P = 2; P <= max_p; ++P) {
    INFO("P " << P);
    typename Pool::Options o;
    o.workers = P - 1;
    o.controls = pmtest::pool::all_controls(500U + static_cast<std::uint64_t>(P));
    Pool pool(o);  // before the twins: the clusters quiesce it as they go
    pmtest::Watchdog wd("the job path with threads", [&pool](std::FILE* f) { pool.dump(f); });
    std::optional<pm::DenormalGuard> ftz;  // the caller's floating-point control, which the workers copy
    if (P % 2 == 1) ftz.emplace();
    {
      PlanTwin<TestType> a;
      PlanTwin<TestType> b;
      a.build(8, true);
      b.build(8, true);
      REQUIRE(b.cl().template bind_executor<typename Pool::Wait>(pool) == pm::Status::ok);
      (void)lockstep<TestType>(a, b, pool, P, 1200, 300U + static_cast<unsigned>(P), 0.08,
                               [&wd] { wd.tick(); });
    }
    for (const Misses misses : {Misses::none, Misses::host, Misses::all}) {
      ChordTwin<TestType> a;
      ChordTwin<TestType> b;
      a.build(8, misses);
      b.build(8, misses);
      REQUIRE(b.cl().template bind_executor<typename Pool::Wait>(pool) == pm::Status::ok);
      (void)lockstep<TestType>(a, b, pool, P, 1200,
                               400U + static_cast<unsigned>(P) + 50U * static_cast<unsigned>(misses), 0.1,
                               [&wd] { wd.tick(); });
      if (misses != Misses::none) CHECK(a.failed_with_passes > 0);
      if (misses == Misses::all) CHECK(a.group_failed_alone + a.group_failed_with_host > 0);
    }
    {
      CapTwin<TestType> a;
      CapTwin<TestType> b;
      a.build(8);
      b.build(8);
      REQUIRE(b.cl().template bind_executor<typename Pool::Wait>(pool) == pm::Status::ok);
      (void)lockstep<TestType>(a, b, pool, P, 1200, 1150U + static_cast<unsigned>(P), 0.02,
                               [&wd] { wd.tick(); });
    }
    pool.quiesce();
    std::uint64_t units = 0;
    for (int w = 1; w < P; ++w) units += pool.counts(w).units.load(std::memory_order_relaxed);
    WARN("job path with threads, P " << P << ": worker units " << units);
    CHECK(units > 0);
  }
}

// Claim: with PlanScene's board split into mode and port ranges (five splits, two of them clamped to
// its 12 modes and 6 ports), a job's samples are still the serial step's, bit for bit, every state and
// per-sample vector the records show (the board's modes and its port rows among them), with and without
// dashpots: a plain job runs the board's free pass as R1's mode ranges and R1b's port ranges and its
// apply as the driver's part, then B4a's mode ranges and B4b's port ranges; an audited one its free
// pass so and its apply whole on the driver. Known efforts land on the board's rows in random samples
// (the efforts' term of both mode-range passes, and has_ext decided from the whole row). Through the
// serial executor with SerialSync and with SpinWait (P = 1) and one of 8 whose workers never come (caps
// 1-8: participant 0 runs every unit, in each cap's preferred order). Method: lockstep(), 1,200 samples a
// run, the serial twin unsplit (the serial step reads no plan), float and double. Exact bits, no
// tolerance.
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
      pm::rt::Executor& ex = mode == 2 ? static_cast<pm::rt::Executor&>(lone) : serial;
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

// Claim: a job that splits two boards at once gives the serial step's bits: each range unit reads and
// writes its own bank's modes, ports and rows, whichever bank it is. BoardPair's boards A (bank 1: 9 modes, 5
// ports) and B (bank 3: 14 modes, 7 ports) with the bar, a host bank never split, between them, efforts on
// every bank's and string's rows; both split, one of them clamped (12 mode ranges asked of A's 9 modes) and
// into a range per mode and port, and one whole beside the other. The plan holds the ranges bank by bank.
// Method: lockstep(), 1,400 samples a run, through the serial executor with SerialSync and with SpinWait and
// one of 8 whose workers never come; the serial twin unsplit; float and double. Exact bits. Coverage: the
// boards' spring carries a force at the start of more than half the jobs.
TEMPLATE_TEST_CASE("the job path gives the serial step's bits with two boards split at once",
                   "[cluster][job]", float, double) {
  using Split = std::pair<int, int>;
  const std::pair<Split, Split> splits[] = {{{3, 2}, {4, 3}}, {{12, 5}, {1, 7}}, {{1, 1}, {5, 2}}};
  unsigned run = 0;
  for (const auto& [sa, sb] : splits)
    for (int mode = 0; mode < 3; ++mode, ++run) {
      INFO("A " << sa.first << " x " << sa.second << ", B " << sb.first << " x " << sb.second << ", mode "
                << mode);
      SerialExecutor serial;
      LoneExecutor lone(8);
      PairTwin<TestType> a;
      PairTwin<TestType> b;
      a.build(8);
      b.build(8, sa, sb);
      using Pair = pmtest::plan::BoardPair<TestType>;
      const pm::ClusterPlan& p = b.cl().job_plan();
      const bool whole = sa.first == 1 && sa.second == 1;
      REQUIRE(p.bank(Pair::kA).role == (whole ? pm::BankRole::whole : pm::BankRole::split));
      REQUIRE(p.bank(Pair::kBar).role == pm::BankRole::whole);
      REQUIRE(p.bank(Pair::kB).role == pm::BankRole::split);
      const int modes_a = whole ? 0 : std::min(sa.first, 9);
      const int ports_a = whole ? 0 : sa.second;
      REQUIRE(p.mode_ranges() == modes_a + sb.first);
      REQUIRE(p.port_ranges() == ports_a + sb.second);
      for (int r = 0; r < p.mode_ranges(); ++r)
        REQUIRE(p.mode_range(r).bank == (r < modes_a ? Pair::kA : Pair::kB));
      for (int r = 0; r < p.port_ranges(); ++r)
        REQUIRE(p.port_range(r).bank == (r < ports_a ? Pair::kA : Pair::kB));
      pm::rt::Executor& ex = mode == 2 ? static_cast<pm::rt::Executor&>(lone) : serial;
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

// Claim: the same with the test pool's threads (the hooked spin policy, every seeded control on, the
// caller under flush-to-zero at odd P, which the workers take from it), at P = 2 ..
// pmtest::pool::max_spin_p() with a random cap per job, the board split 3 x 2 and 12 x 6 (a unit per
// mode pair and per port), and BoardPair's two boards split at once (3 x 2 and 4 x 3): the job's bits are
// the serial step's and the workers ran units. No race (ThreadSanitizer, in the tsan label): a range unit
// writes its own range of its board alone, and the port ranges read the modes only after the completion
// count that closes the mode ranges. No hang (the watchdog). Method: lockstep(), 1,200 samples per split
// and P, float and double.
TEMPLATE_TEST_CASE("the job path gives the serial step's bits on PlanScene with its board split, threads",
                   "[cluster][job][tsan]", float, double) {
  using Pool = pmtest::pool::TestPool<pmtest::pool::HookedSpinWait>;
  const int max_p = pmtest::pool::max_spin_p();  // 4 under TSan, PM_P3_MAX_P = 8 under ci_local.sh tsan
  if (max_p < 2) SKIP("one core: no worker to run beside the caller");
  const std::pair<int, int> splits[] = {{3, 2}, {12, 6}};
  for (int P = 2; P <= max_p; ++P) {
    INFO("P " << P);
    typename Pool::Options o;
    o.workers = P - 1;
    o.controls = pmtest::pool::all_controls(800U + static_cast<std::uint64_t>(P));
    Pool pool(o);  // before the twins: the clusters quiesce it as they go
    pmtest::Watchdog wd("the split board's job path with threads", [&pool](std::FILE* f) { pool.dump(f); });
    std::optional<pm::DenormalGuard> ftz;  // the caller's floating-point control, which the workers copy
    if (P % 2 == 1) ftz.emplace();
    for (const auto& [m, q] : splits) {
      INFO("split " << m << " x " << q);
      PlanTwin<TestType> a;
      PlanTwin<TestType> b;
      a.build(8, true);
      b.build(8, true, m, q);
      REQUIRE(b.cl().template bind_executor<typename Pool::Wait>(pool) == pm::Status::ok);
      (void)lockstep<TestType>(a, b, pool, P, 1200, 700U + static_cast<unsigned>(P * 16 + m), 0.08,
                               [&wd] { wd.tick(); });
    }
    {
      INFO("two boards");
      PairTwin<TestType> a;
      PairTwin<TestType> b;
      a.build(8);
      b.build(8, {3, 2}, {4, 3});
      REQUIRE(b.cl().template bind_executor<typename Pool::Wait>(pool) == pm::Status::ok);
      (void)lockstep<TestType>(a, b, pool, P, 1200, 950U + static_cast<unsigned>(P), 0.08,
                               [&wd] { wd.tick(); });
    }
    pool.quiesce();
    std::uint64_t units = 0;
    for (int w = 1; w < P; ++w) units += pool.counts(w).units.load(std::memory_order_relaxed);
    WARN("split board's job path with threads, P " << P << ": worker units " << units);
    CHECK(units > 0);
  }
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
// empties it. Method: the calls in turn on PlanScene's cluster with a log of 6 entries, on a cluster
// of bound 0, and on a KeyChord's (its groups, its fast cluster).
TEMPLATE_TEST_CASE("the input log refuses as documented, staging nothing", "[cluster][job][inputs]", float,
                   double) {
  using Cl = pm::Cluster<TestType>;
  // The executor before the scene: the scene's cluster quiesces it as it goes (the asan build caught
  // the reverse order: the cluster's destructor read the executor gone before it).
  SerialExecutor serial;
  PlanScene<TestType> sc;
  sc.build(2);
  Cl& c = sc.cl();
  CHECK(c.input_log_capacity() > 0);
  CHECK(c.staged_inputs() == 0);
  CHECK(c.stage_bank_effort(-1, 0, 0, 1.0) == pm::Status::invalid_argument);
  CHECK(c.stage_bank_effort(32, 0, 0, 1.0) == pm::Status::invalid_argument);
  CHECK(c.stage_bank_effort(256 + 3, 0, 0, 1.0) == pm::Status::invalid_argument);  // no wrap into 3
  CHECK(c.stage_bank_effort(0, -1, 0, 1.0) == pm::Status::invalid_argument);
  CHECK(c.stage_bank_effort(0, 4, 0, 1.0) == pm::Status::invalid_argument);     // 4 banks
  CHECK(c.stage_bank_effort(0, 0, 6, 1.0) == pm::Status::invalid_argument);     // the board's 6 ports
  CHECK(c.stage_bank_effort(0, 1, 2, 1.0) == pm::Status::invalid_argument);     // the bar's 2
  CHECK(c.stage_string_effort(0, 13, 0, 1.0) == pm::Status::invalid_argument);  // 13 strings
  CHECK(c.stage_string_effort(0, 0, 1, 1.0) == pm::Status::invalid_argument);   // one interior port
  CHECK(c.stage_string_effort(0, -1, 0, 1.0) == pm::Status::invalid_argument);
  CHECK(c.stage_fast_bank_effort(0, 0, 0, 0, 1.0) == pm::Status::invalid_argument);  // no group
  CHECK(c.stage_fast_string_effort(-1, 0, 0, 0, 1.0) == pm::Status::invalid_argument);
  CHECK(c.staged_inputs() == 0);
  // In sample order: a later sample, the same again, then an earlier one refused.
  REQUIRE(c.stage_bank_effort(5, 0, 1, 0.1) == pm::Status::ok);
  REQUIRE(c.stage_string_effort(5, 2, 0, 0.2) == pm::Status::ok);
  CHECK(c.stage_bank_effort(4, 0, 1, 0.1) == pm::Status::invalid_argument);
  CHECK(c.staged_inputs() == 2);
  // A job too short for the inputs: refused, nothing run, the log kept.
  REQUIRE(c.template bind_executor<SerialSync>(serial) == pm::Status::ok);
  const std::int64_t t0 = c.sample_time();
  const int n = left_in_tick(c);
  if (n > 5) {
    REQUIRE(serial.begin_block(1, 1) == pm::Status::ok);
    CHECK(c.template run_job<false>(5, 1) == pm::Status::invalid_argument);
    CHECK(c.sample_time() == t0);
    CHECK(c.staged_inputs() == 2);
    CHECK(c.template run_job<false>(6, 1) == pm::Status::ok);
    serial.end_block();
    CHECK(c.staged_inputs() == 0);
  }
  // drop_staged_inputs empties the log.
  REQUIRE(c.stage_bank_effort(0, 0, 0, 0.1) == pm::Status::ok);
  CHECK(c.drop_staged_inputs() == pm::Status::ok);
  CHECK(c.staged_inputs() == 0);
  // A full log: Capacity::input_log entries, then out_of_memory, nothing staged.
  {
    pmtest::OwnedBank<TestType> bank(4, 2, 48000.0);
    pmtest::plan::fill_bank(bank.bank, 90.0, 5.0, 0.1, 48000.0, 0.2);
    typename Cl::Capacity cap{
        .banks = 1, .strings = 0, .ports = 0, .junctions = 0, .contacts = 0, .terms = 0, .host_ports = 0};
    cap.input_log = 6;
    pmtest::OwnedCluster<TestType> oc(cap, 48000.0);
    REQUIRE(oc.cluster.add_bank(&bank.bank) == 0);
    REQUIRE(oc.cluster.prepare() == pm::Status::ok);
    CHECK(oc.cluster.input_log_capacity() == 6);
    for (int i = 0; i < 6; ++i) REQUIRE(oc.cluster.stage_bank_effort(i, 0, i % 2, 0.01) == pm::Status::ok);
    CHECK(oc.cluster.stage_bank_effort(6, 0, 0, 0.01) == pm::Status::out_of_memory);
    CHECK(oc.cluster.staged_inputs() == 6);
    // A participant bound of 0 carves no log.
    typename Cl::Capacity none = cap;
    none.max_participants = 0;
    pmtest::OwnedCluster<TestType> z(none, 48000.0);
    REQUIRE(z.cluster.add_bank(&bank.bank) == 0);
    CHECK(z.cluster.input_log_capacity() == 0);
    CHECK(z.cluster.stage_bank_effort(0, 0, 0, 0.01) == pm::Status::out_of_memory);
    CHECK(z.cluster.staged_inputs() == 0);
  }
  // A KeyChord: its groups' fast clusters through the host; the fast cluster itself refuses.
  ChordTwin<TestType> ch;
  ch.build(2);
  Cl& host = ch.cl();
  CHECK(host.stage_fast_bank_effort(0, 0, 0, 0, 0.1) == pm::Status::ok);
  CHECK(host.stage_fast_bank_effort(1, 0, 0, 0, 0.1) == pm::Status::ok);
  CHECK(host.stage_fast_bank_effort(2, 0, 0, 0, 0.1) == pm::Status::invalid_argument);  // two groups
  CHECK(host.stage_fast_bank_effort(0, 0, 1, 0, 0.1) == pm::Status::invalid_argument);  // one fast bank
  CHECK(host.stage_fast_bank_effort(0, 0, 0, 1, 0.1) == pm::Status::invalid_argument);  // one port
  CHECK(host.stage_fast_string_effort(0, 0, 3, 1, 0.1) == pm::Status::ok);              // 4 strings, 2 ports
  CHECK(host.stage_fast_string_effort(0, 0, 4, 0, 0.1) == pm::Status::invalid_argument);
  CHECK(host.stage_fast_string_effort(0, 0, 0, 2, 0.1) == pm::Status::invalid_argument);
  CHECK(host.staged_inputs() == 3);
  CHECK(ch.fast(0).stage_bank_effort(0, 0, 0, 0.1) == pm::Status::invalid_argument);  // a held fast cluster
  CHECK(ch.fast(0).staged_inputs() == 0);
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
  const pm::t21::Recorder<TestType> ra(a.parts);
  const pm::t21::Recorder<TestType> rb(b.parts);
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
                      : b.cl().stage_string_effort(x.offset, x.index, x.port, x.value)) == pm::Status::ok);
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
    REQUIRE(one_job(serial, b.cl(), n, 1, true) == pm::Status::ok);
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
  pm::Cluster<T>* c = nullptr;
  Note notes[3 * pm::kControlPeriod] = {};
  int n = 0;
  bool misuse = false;
  pm::Status nested_run = pm::Status::ok, nested_stage = pm::Status::ok, nested_drop = pm::Status::ok;
  void note(int hook, int sample) noexcept PM_NONBLOCKING {
    if (n < static_cast<int>(std::size(notes)))
      notes[n++] = Note{hook, sample, c->sample_time(), ClusterTestAccess::tick(*c), c->energy()};
  }
  template <bool Audit>
  void at_sample_begin(int sample) noexcept PM_NONBLOCKING {
    note(0, sample);
    if (misuse) {
      nested_run = c->template run_job<Audit>(1, 1);
      nested_stage = c->stage_bank_effort(31, 0, 0, 1.0);
      nested_drop = c->drop_staged_inputs();
    }
  }
  template <bool Audit>
  void after_tail(int sample) noexcept PM_NONBLOCKING {
    note(1, sample);
  }
  template <bool Audit>
  void at_sample_end(int sample) noexcept PM_NONBLOCKING {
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
  REQUIRE(b.cl().template bind_executor<SerialSync>(serial, &hooks) == pm::Status::ok);
  const pm::t21::Recorder<TestType> ra(a.parts);
  const pm::t21::Recorder<TestType> rb(b.parts);
  int ticks_with_update = 0;
  for (int j = 0; j < 40; ++j) {
    const std::int64_t k = a.cl().sample_time();
    if (j % 3 == 1) {  // a dashpot switched at the next tick, inside the job
      REQUIRE(a.cl().stage_string_update(PlanScene<TestType>::kDashed[j % 5]) == pm::Status::ok);
      REQUIRE(b.cl().stage_string_update(PlanScene<TestType>::kDashed[j % 5]) == pm::Status::ok);
    }
    if (k % pm::kControlPeriod == 0 && a.cl().staged_strings() > 0) ++ticks_with_update;
    const int n = left_in_tick(a.cl());
    const bool audit = (j & 1) != 0;
    hooks.misuse = j == 7;
    if (j == 7) REQUIRE(b.cl().stage_bank_effort(n - 1, 0, 0, 0.02) == pm::Status::ok);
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
    REQUIRE(one_job(serial, b.cl(), n, 1, audit) == pm::Status::ok);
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
      CHECK(hooks.nested_run == pm::Status::not_ready);
      CHECK(hooks.nested_stage == pm::Status::not_ready);
      CHECK(hooks.nested_drop == pm::Status::not_ready);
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

/// An output path in small, as hooks with a trailing output unit (pm::TrailingJobHooks) over PlanScene's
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
  struct alignas(pm::rt::kSharingGranule) Capture {
    double flow[kPorts] = {};
    double energy = 0.0;
    std::int64_t clock = -1;
  };
  /// The unit's state (one participant per job; participant 0's between jobs).
  struct alignas(pm::rt::kSharingGranule) Unit {
    double state = 0.0;            ///< the filter's
    int next = 0;                  ///< the job's sample it must see next
    int misplaced = 0;             ///< trails out of place
    const char* ran_on = nullptr;  ///< the thread of the last trail (thread_mark)
  };
  pm::Cluster<T>* c = nullptr;
  const pm::ModalBank<T>* board = nullptr;
  double* out = nullptr;         ///< the outputs, sample k of the run at out[k]
  std::int64_t first = 0;        ///< the running job's first sample in the run
  const char* caller = nullptr;  ///< the thread that calls run_job
  Capture ring[pm::kControlPeriod];
  Unit unit;
  double sum = 0.0;        ///< participant 0's fold
  int jobs = 0;            ///< after_job calls
  int early = 0;           ///< of them, before the job's last trail
  int on_a_worker = 0;     ///< jobs whose last trail ran on another thread than the caller's
  int off_the_caller = 0;  ///< after_job calls on another thread than the caller's: must stay 0

  // The thread's mark is a thread_local, which -Wfunction-effects forbids in nonblocking code: the
  // pools' escape for these test hooks.
  PM_POOLS_ESCAPE_BEGIN
  /// An address of the calling thread's own.
  static const char* thread_mark() noexcept PM_NONBLOCKING {
    thread_local char mark = 0;
    return &mark;
  }
  template <bool Audit>
  void at_sample_begin(int /*s*/) noexcept PM_NONBLOCKING {}
  template <bool Audit>
  void after_tail(int /*s*/) noexcept PM_NONBLOCKING {}
  template <bool Audit>
  void at_sample_end(int s) noexcept PM_NONBLOCKING {
    Capture& r = ring[s];
    for (int p = 0; p < kPorts; ++p) r.flow[p] = board->flow_end(p);
    r.energy = Audit ? c->energy() : 0.0;
    r.clock = c->sample_time();
  }
  template <bool Audit>
  void trail(int s) noexcept PM_NONBLOCKING {
    const Capture& r = ring[s];
    unit.misplaced += s == unit.next && r.clock == first + s + 1 ? 0 : 1;
    unit.next = s + 1;
    double x = 1e-3 * r.energy;
    for (const double f : r.flow) x += f;
    unit.state = 0.75 * unit.state + x;
    out[first + s] = unit.state;
    unit.ran_on = thread_mark();
  }
  template <bool Audit>
  void after_job(int n) noexcept PM_NONBLOCKING {
    early += unit.next == n ? 0 : 1;
    unit.next = 0;
    for (int s = 0; s < n; ++s) sum = 0.5 * sum + out[first + s];
    ++jobs;
    on_a_worker += unit.ran_on == caller ? 0 : 1;
    off_the_caller += thread_mark() == caller ? 0 : 1;
  }
  PM_POOLS_ESCAPE_END
};

/// PlanScene twins with the output path above, for `samples` samples: a stepped serially with the hooks'
/// members called around each step, b in jobs on ex (bound with Wait and its hooks) of random length
/// (never across a tick or an event), cap (1 .. max_cap) and Audit; the board split when asked. After
/// every job the outputs, the filter's state, the fold and the records (T21's) compared on bit patterns.
/// Returns b's hooks' counts of jobs whose trail ran on a worker.
template <class T, class Wait, class Tick>
int trailing_lockstep(pm::rt::Executor& ex, int max_cap, std::int64_t samples, unsigned seed, bool split,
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
    h->caller = OutputHooks<T>::thread_mark();
  }
  REQUIRE(b.cl().template bind_executor<Wait>(ex, &hb) == pm::Status::ok);
  const pm::t21::Recorder<T> ra(a.parts), rb(b.parts);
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
    REQUIRE(one_job(ex, b.cl(), n, cap, audit) == pm::Status::ok);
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

// Claim: the same with the test pool's threads, P = 2 .. max_spin_p() (8, or 4 under ThreadSanitizer;
// never above the cores), a worker taking the unit and trailing the driver through its captures: with
// every seeded control (workers late, absent, delayed, a perturbed claim order, the straggler), with one
// worker inside a job at a time, and with every worker held until the caller has left (caller_first: the
// caller takes the unit itself, so it cannot wait on a worker that has not come: no hang); some job's
// unit ran on a worker, none under caller_first. No race (ThreadSanitizer, in the tsan label), no hang
// (the watchdog). Method: trailing_lockstep() over 900 samples per P and mode.
TEMPLATE_TEST_CASE("the trailing output unit gives the serial loop's outputs with the test pool's threads",
                   "[cluster][job][trailing][tsan]", float, double) {
  using Pool = pmtest::pool::TestPool<pmtest::pool::HookedSpinWait>;
  using pmtest::pool::Serialize;
  const int max_p = pmtest::pool::max_spin_p();
  if (max_p < 2) SKIP("one core: no worker to run beside the caller");
  int on_workers = 0;
  for (int P = 2; P <= max_p; ++P)
    for (const Serialize mode : {Serialize::none, Serialize::workers, Serialize::caller_first}) {
      INFO("P " << P << ", serialization " << static_cast<int>(mode));
      typename Pool::Options o;
      o.workers = P - 1;
      o.controls = pmtest::pool::all_controls(40U + static_cast<std::uint64_t>(P), mode);
      Pool pool(o);
      pmtest::Watchdog wd("the trailing output unit with threads", [&pool](std::FILE* f) { pool.dump(f); });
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
  REQUIRE(b.cl().template bind_executor<SerialSync>(serial, &hooks) == pm::Status::ok);
  const pm::t21::Recorder<TestType> ra(a.parts);
  const pm::t21::Recorder<TestType> rb(b.parts);
  // Run to the sample before a tick, audited, then stage the failing commit on string 2 in both. The
  // audited run leaves an audit that is not zero, so that the first audited job below shows its
  // zeroing: after plain jobs alone the audit is zero already, and a job that skipped the zeroing
  // would pass (the checker's mutant D10, round 1).
  const int n0 = left_in_tick(a.cl());
  for (int i = 0; i < n0; ++i) a.cl().template step<true>();
  REQUIRE(one_job(serial, b.cl(), n0, 1, true) == pm::Status::ok);
  REQUIRE(b.cl().last_audit().dissipated != 0.0);
  REQUIRE(compare_records(ra, rb, a.cl().sample_time() - 1, true).empty());
  a.hook.mode[2] = b.hook.mode[2] = 2;
  REQUIRE(a.cl().stage_string_update(2) == pm::Status::ok);
  REQUIRE(b.cl().stage_string_update(2) == pm::Status::ok);
  for (int j = 0; j < 4; ++j) {
    INFO("job " << j);
    const int n = std::min(1 + (j * 11) % pm::kControlPeriod, left_in_tick(b.cl()));  // never across a tick
    const bool audit = j % 2 == 0;
    // Efforts on a bank row and a string row at two samples, accumulating while unprepared.
    const std::vector<int> at = n > 1 ? std::vector<int>{0, n - 1} : std::vector<int>{0};  // the samples
    for (const int i : at) {
      REQUIRE(b.cl().stage_bank_effort(i, 0, 1, 0.01 * (j + 1)) == pm::Status::ok);
      REQUIRE(b.cl().stage_string_effort(i, 12, 0, -0.02) == pm::Status::ok);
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
    REQUIRE(one_job(serial, b.cl(), n, 1, audit) == pm::Status::ok);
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
    const pmtest::plan::StringPlan& p = pmtest::plan::scene_strings()[2];
    const double pos[1] = {0.11 + 0.013 * 2.0};
    REQUIRE(pm::configure_cb_string(*t->sc.strings[2], pmtest::plan::string_at(p.f0, p.max_modes), pos) ==
            pm::Status::ok);
    REQUIRE(t->cl().prepare() == pm::Status::ok);
  }
  for (int j = 0; j < 20; ++j) {
    const int n = left_in_tick(a.cl());
    for (int i = 0; i < n; ++i) a.cl().template step<true>();
    REQUIRE(one_job(serial, b.cl(), n, 1, true) == pm::Status::ok);
    const std::string diff = compare_records(ra, rb, a.cl().sample_time() - 1, true);
    INFO("after the fix, job " << j << ": " << diff);
    REQUIRE(diff.empty());
  }
  // A cluster never prepared: its jobs advance the clock, add the inputs and run the hooks.
  {
    NotingHooks<TestType> h2;
    pmtest::OwnedBank<TestType> b1(4, 2, 48000.0), b2(4, 2, 48000.0);
    pmtest::plan::fill_bank(b1.bank, 90.0, 5.0, 0.1, 48000.0, 0.2);
    pmtest::plan::fill_bank(b2.bank, 90.0, 5.0, 0.1, 48000.0, 0.2);
    typename pm::Cluster<TestType>::Capacity cap{
        .banks = 1, .strings = 0, .ports = 0, .junctions = 0, .contacts = 0, .terms = 0, .host_ports = 0};
    pmtest::OwnedCluster<TestType> x(cap, 48000.0);
    pmtest::OwnedCluster<TestType> y(cap, 48000.0);
    REQUIRE(x.cluster.add_bank(&b1.bank) == 0);
    REQUIRE(y.cluster.add_bank(&b2.bank) == 0);
    h2.c = &y.cluster;
    REQUIRE(y.cluster.template bind_executor<SerialSync>(serial, &h2) == pm::Status::ok);
    REQUIRE(y.cluster.stage_bank_effort(3, 0, 1, 0.5) == pm::Status::ok);
    x.cluster.template step<true>();
    x.cluster.template step<true>();
    x.cluster.template step<true>();
    x.cluster.external_bank_effort(0, 1, 0.5);
    for (int i = 0; i < 2; ++i) x.cluster.template step<true>();
    REQUIRE(one_job(serial, y.cluster, 5, 1, true) == pm::Status::ok);
    CHECK(y.cluster.sample_time() == x.cluster.sample_time());
    CHECK(h2.n == 15);
    // The efforts wait in the row: both clusters, prepared now, step with them at their next sample.
    REQUIRE(x.cluster.prepare() == pm::Status::ok);
    REQUIRE(y.cluster.prepare() == pm::Status::ok);
    for (int i = 0; i < 27; ++i) x.cluster.template step<false>();
    REQUIRE(one_job(serial, y.cluster, 27, 1, false) == pm::Status::ok);
    for (int m = 0; m < 4; ++m) {
      CHECK(b1.bank.position(m) == b2.bank.position(m));
      CHECK(b1.bank.velocity(m) == b2.bank.velocity(m));
    }
    CHECK(b1.bank.velocity(0) != 0.0);
  }
}
