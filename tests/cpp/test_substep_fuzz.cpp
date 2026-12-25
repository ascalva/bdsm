// Configuration-sequence fuzz of sub-stepped groups shared between clusters (ADR-0002 6.2;
// Cluster::add_substep_group and substep.hpp state the rules). Each sequence builds two or three
// host clusters (two lumped boards each and a host-rate string) and one to three sets, each a
// sub-stepped key's fast side (StringKey's: a rigid hammer, the unison's strings, a felt contact per
// unison string; C6 to E7, unison 1 to 3, dampers or not, K = 1, 2 or 4) with its group, and makes a
// random sequence of the public configuration calls, interleaved with steps: cluster and group init()
// (failing ones included: a bad capacity, a null fast cluster, another set's fast cluster or a host
// as the fast cluster, a wrong K, too few modes), add_substep_group, add_substep_string, the other
// add_ calls (a fast cluster's spare soft bank, a spare string, attached or not and possibly twice,
// a junction, a group of its own, a contact; the host's boards and string), set_string_runs,
// prepare(), sync_boundaries() of hosts and of fast clusters, stage_string_update and
// update_string_impedances (a commit hook that sets the string's damper), a fast cluster's own
// prepare(), set_string_runs, set_spring_damper and stage_string_update, states set directly on fast
// banks, boards and contacts, strikes, known efforts, energy(); and, now and then, a group that
// stepped taken by a host initialized again (its strings attached anew in a random order). A second
// case builds the fast clusters with their strings in a random order now and then (numbered anew).
// Invariants:
//   - no crash and no sanitizer report (the asan preset runs it);
//   - every call returns ok or one of its documented refusals; the refusals the rules name are made
//     (a group already the cluster's, a group another cluster holds, a group not initialized, a fast
//     cluster's configuration calls while its host holds it, a held group's init(), an attach of a
//     string the list holds under any index, an attach that would need the entry of a string the fast
//     cluster holds, and prepare() of a list that is not exactly the host's own attaches: a model of
//     each list, entry by entry, names the cluster whose attach made it), and an add_ call that is
//     accepted returns the next index;
//   - an attach takes the string's own held state (substep.hpp): as a model recorded it when the
//     group's list was last emptied, or at rest for a string the group has not had since its init()
//     or whose entry an attach took (one the fast cluster no longer holds: a model of the strings the
//     group has entries for names them), in every sequence;
//   - a refused call changes nothing: the configuration (every cluster's flags and sample time,
//     every group's holder and list) is the same after it, and a mirror world that gets only the
//     accepted calls stays bit for bit the same as this one (every state and record, after every
//     call and step);
//   - a configuration built without interference (no other cluster's call or group init() on its
//     groups since the host added them, its attaches covering the fast strings) prepares as a twin
//     built fresh from it does, and a configuration prepare() takes prepares fresh: the twin replays
//     the host's, its groups' and its fast clusters' accepted calls on fresh objects;
//   - the host then renders bit for bit as that twin, the components' states copied into it (and its
//     groups' held states, which the attaches carry), whenever the twin can start from the same state
//     (the host's groups' lists attached since the groups last stepped or carried a held flow, their
//     contacts set since they last stepped, every bank's state set, cleared or carved since it last
//     stepped), and at K = 1 with the fast strings at rest relative to held flows on their records
//     also as the host-rate key (the fast sides attached to the host) to 1e-11 of the boards' and the
//     compressions' peaks (at least 10 um/s and 1 um: end_k1), until a state is set on a fast string's bank;
//     T3 holds at every step (1e-11).
// BDSM_SUBSTEP_FUZZ_SEQUENCES sets the sequence count (default 150), BDSM_SUBSTEP_FUZZ_SEED the first
// seed (default 1): sequence i runs seed + i, so a failure's seed reruns it alone, and
// BDSM_SUBSTEP_FUZZ_TRACE prints each call.
//
// The threaded case (ADR-0003 7.4; the P3 plan, P3.6): the same sequences, the world's hosts stepping in
// jobs on a test pool of 2 to 8 participants while its mirror and its twins step serially, so every
// comparison above now holds a job to the serial step's bits. A host binds the pool at its first prepared
// step after an init(), and stays bound: every configuration call then falls between its jobs, on workers
// that may still be on their way out of the last one (a third of them held at a claim until the next job
// or a quiesce(); how many calls of prepare() met one is counted), and each prepare() quiesces them and
// builds the plan again. Binding must succeed, and a bound host's prepare() return what the mirror's does:
// no sequence makes the one topology a job refuses and step() takes, a part used twice. Jobs are one sample
// long, since the sequence compares every step; each at a cap of its own; the known efforts of a bound host,
// its fast clusters' among them, go through its input log. BDSM_SUBSTEP_FUZZ_SEQUENCES sets its count too
// (default 100). A sequence's participants come from its seed and the largest count, BDSM_P3_MAX_P or the
// default's, so a failure names them: it takes the same BDSM_P3_MAX_P to run again.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <initializer_list>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/assemblies/dampers.hpp"
#include "bdsm/assemblies/piano_tables.hpp"
#include "bdsm/assemblies/string_key.hpp"
#include "bdsm/junctions/cluster.hpp"
#include "bdsm/resonators/mode_design.hpp"
#include "bdsm/resonators/string_modes.hpp"

#include "test_pool.hpp"
#include "timed_policies.hpp"
#include "watchdog.hpp"

// A twin built fresh takes the held state of the group it copies: each string's held flow, its
// predictor's previous flow and its host-rate record, which the string's attach carries (substep.hpp).
namespace bdsm {
struct SubstepTestAccess {
  static void copy_held(SubstepGroup<double>& to, const SubstepGroup<double>& from) noexcept {
    for (int k = 0; k < to.n_str_ && k < from.n_str_; ++k) {
      SubstepString<double>& t = to.str_[k];
      const SubstepString<double>& f = from.str_[k];
      t.vhat = f.vhat;
      t.vhat_prev = f.vhat_prev;
      t.vrun = f.vrun;
      t.slow.u_b = f.slow.u_b;
      t.slow.v_b = f.slow.v_b;
      t.slow.v_b_now = f.slow.v_b_now;
    }
  }
};
}  // namespace bdsm

namespace {

using Cl = bdsm::Cluster<double>;
using Group = bdsm::SubstepGroup<double>;
using Bank = bdsm::ModalBank<double>;
using Str = bdsm::CBString<double>;
using bdsm::Status;

constexpr double kFs = 48000.0;
constexpr int kHosts = 3;
constexpr int kSets = 3;
constexpr int kStrMax = 7;  // a set's strings: up to six of the unison, and a spare
constexpr int kSlots = 24;  // a host's strings
constexpr int kNone = -1;
/// build_twin's result when a replayed call returned another index than it did in the world.
constexpr Status kReplayFailed = static_cast<Status>(99);

int env_int(const char* name, int fallback) {
  const char* v = std::getenv(name);
  return v != nullptr ? std::max(1, std::atoi(v)) : fallback;
}

struct Rng {
  std::uint64_t s;
  std::uint64_t next() {  // splitmix64
    std::uint64_t z = (s += 0x9e3779b97f4a7c15ULL);
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
    return z ^ (z >> 31);
  }
  int below(int n) { return n <= 1 ? 0 : static_cast<int>(next() % static_cast<std::uint64_t>(n)); }
  double unit() { return static_cast<double>(next() >> 11) * 0x1.0p-53; }
  bool chance(double p) { return unit() < p; }
  double uniform(double lo, double hi) { return lo + (hi - lo) * unit(); }
};

struct SetSpec {
  int note = 84;
  int unison = 1;
  int K = 2;
  bool damped = false;
};

/// A host's capacity: room for the host-rate key at K = 1 too (hammers, ports, contacts); `participants`: the
/// most its jobs may run with (the threaded case's world; elsewhere the caller alone).
Cl::Capacity host_cap(int participants = 1) {
  Cl::Capacity c;
  c.max_participants = participants;
  c.banks = 6;
  c.strings = kSlots;
  c.ports = 24;
  c.junctions = 1;
  c.contacts = 9;
  c.terms = 32;
  c.host_ports = 4;
  c.substep_groups = 4;
  return c;
}
Cl::Capacity fast_cap() {  // room for the spare parts
  Cl::Capacity c;
  c.banks = 3;
  c.strings = kStrMax;
  c.ports = 17;
  c.junctions = 1;
  c.contacts = 4;
  c.terms = 16;
  c.host_ports = 2;
  c.substep_groups = 1;
  return c;
}

/// The commit hook of every host (Cluster::set_string_commit_hook): string s's dashpot to c[s].
struct Hook {
  Str* str[kSlots] = {};
  double c[kSlots] = {};
  static void run(void* ctx, int s) noexcept BDSM_NONBLOCKING {
    auto* h = static_cast<Hook*>(ctx);
    if (s >= 0 && s < kSlots && h->str[s] != nullptr) (void)h->str[s]->set_dashpot(h->c[s]);
  }
};

/// Every object of a sequence, built the same way for the world, its mirror, a twin and a host-rate
/// key: the components (never initialized again), the clusters and groups (each on an arena of its
/// own, reset at each init()).
struct World {
  int participants = 1;  ///< what its hosts' jobs may run with (host_cap)
  SetSpec spec[kSets];
  bdsm::StringKeySpec key[kSets];
  int nstr[kSets] = {};  // the unison's strings; fstr[i][nstr[i]] is the spare
  int total[kSets] = {};
  double c_full[kSets][kStrMax] = {};
  std::unique_ptr<bdsm::HeapArena> comp;
  Bank board[kHosts][2];
  Str hstr[kHosts];
  Bank hammer[kSets];
  Bank soft[kSets];
  Str fstr[kSets][kStrMax];
  Cl host[kHosts];
  Cl fast[kSets];
  Group group[kSets];
  std::unique_ptr<bdsm::HeapArena> host_arena[kHosts], fast_arena[kSets], group_arena[kSets];
  Hook hook[kHosts];
  double pos[kSets][3] = {};

  [[nodiscard]] bdsm::StringPhysics polar(int i, int k) const {
    return bdsm::StringKey<double>::polarized(key[i], k / 2, k % 2);
  }
  [[nodiscard]] static bdsm::StringPhysics hpolar() {
    return bdsm::StringKey<double>::polarized(bdsm::default_piano_key(100, kFs), 0, 0);
  }

  /// The hosts leave their executor before their arenas go (members end in reverse order).
  ~World() {
    for (Cl& c : host) c.unbind_executor();
  }
  explicit World(const SetSpec (&s)[kSets], int job_participants = 1) : participants(job_participants) {
    std::size_t bytes = 64 * bdsm::Arena::kAlign + (2 * kHosts + 2 * kSets) * Bank::required_bytes(1, 1);
    int all_modes = 0;
    for (int i = 0; i < kSets; ++i) {
      spec[i] = s[i];
      key[i] = bdsm::default_piano_key(s[i].note, kFs);
      key[i].unison = s[i].unison;
      key[i].substeps = s[i].K;
      key[i].damper = bdsm::default_piano_damper(s[i].note);
      key[i].damper.has_damper = true;  // also above F6, where the piano has none
      nstr[i] = 2 * s[i].unison;
      for (int k = 0; k <= nstr[i]; ++k) {
        const int n = bdsm::string_mode_count(polar(i, k < nstr[i] ? k : 0), kFs);
        bytes += Str::required_bytes(n, 3);
        all_modes += n;
        if (k < nstr[i]) total[i] += n;
      }
    }
    bytes += kHosts * Str::required_bytes(bdsm::string_mode_count(hpolar(), kFs), 1);
    comp = std::make_unique<bdsm::HeapArena>(bytes);
    const bdsm::StringKeySpec k60 = bdsm::default_piano_key(60, kFs);
    for (int h = 0; h < kHosts; ++h) {
      for (int j = 0; j < 2; ++j) {
        bdsm::ModeCoeffs bc;
        REQUIRE(board[h][j].init(*comp, 1, 1, kFs) == Status::ok);
        REQUIRE(bdsm::design_physical_mode(k60.board.mass_kg * (1.0 + 0.5 * j + 0.25 * h),
                                           k60.board.resistance_kg_s, k60.board.stiffness_n_m, kFs,
                                           bc) == Status::ok);
        board[h][j].set_mode(0, bc);
        board[h][j].set_weight(0, 0, 1.0);
        board[h][j].prepare();
      }
      const double hp[1] = {0.37};
      REQUIRE(hstr[h].init(*comp, bdsm::string_mode_count(hpolar(), kFs), 1, kFs) == Status::ok);
      REQUIRE(bdsm::configure_cb_string(hstr[h], hpolar(), std::span<const double>(hp, 1)) == Status::ok);
      host_arena[h] = std::make_unique<bdsm::HeapArena>(Cl::required_bytes(host_cap(participants)) +
                                                        8 * bdsm::Arena::kAlign);
      host[h].set_string_commit_hook(&Hook::run, &hook[h]);
    }
    for (int i = 0; i < kSets; ++i) {
      const double fsf = s[i].K * kFs;
      bdsm::ModeCoeffs mc;
      REQUIRE(hammer[i].init(*comp, 1, 1, fsf) == Status::ok);
      REQUIRE(bdsm::design_rigid_body(key[i].hammer.mass_kg, fsf, mc) == Status::ok);
      hammer[i].set_mode(0, mc);
      hammer[i].set_weight(0, 0, 1.0);
      hammer[i].prepare();
      REQUIRE(soft[i].init(*comp, 1, 1, fsf) == Status::ok);
      REQUIRE(bdsm::design_physical_mode(0.01, 0.1, 1e4, fsf, mc) == Status::ok);
      soft[i].set_mode(0, mc);
      soft[i].set_weight(0, 0, 1.0);
      soft[i].prepare();
      pos[i][0] = key[i].hammer.strike_position;
      pos[i][1] = 0.53;
      pos[i][2] = s[i].damped ? key[i].damper.position : 0.71;
      for (int k = 0; k <= nstr[i]; ++k) {
        const bdsm::StringPhysics sp = polar(i, k < nstr[i] ? k : 0);
        REQUIRE(fstr[i][k].init(*comp, bdsm::string_mode_count(sp, kFs), 3, fsf) == Status::ok);
        REQUIRE(bdsm::configure_cb_string(fstr[i][k], sp, std::span<const double>(pos[i], 3)) == Status::ok);
        if (!s[i].damped) continue;
        c_full[i][k] =
            bdsm::damper_c_for_t60(sp, key[i].damper.position, key[i].damper.width_m, key[i].damper.t60_s);
        REQUIRE(bdsm::configure_damper(fstr[i][k], sp, 2, key[i].damper, c_full[i][k]) == Status::ok);
      }
      fast_arena[i] =
          std::make_unique<bdsm::HeapArena>(Cl::required_bytes(fast_cap()) + 8 * bdsm::Arena::kAlign);
      group_arena[i] = std::make_unique<bdsm::HeapArena>(
          Group::required_bytes(2 * all_modes, 4, 2 * all_modes) + 8 * bdsm::Arena::kAlign);
    }
  }
};

// ------------------------------------------------------------------ the model: accepted calls

struct HOp {  // an accepted configuration call on a host
  enum Kind : std::uint8_t { bank, string, group, sub, runs } k;
  int a = 0, b = 0, c = 0;  // bank: board a; string: host bank a; group: set a; sub: group index a,
  double w = 1.0;           // fast string b, host bank c; runs: a = on
};
struct FOp {  // an accepted configuration call on a fast cluster
  enum Kind : std::uint8_t { hammer, soft, string, attached, bport, sport, contact, rigid, group } k;
  int a = 0, b = 0;  // string: fstr index a; bport: bank a, port b; sport: string a, port b; group: set a
  bdsm::Term t[3] = {};
  int nt = 0;
};
struct HostM {
  bool init = false;
  std::vector<HOp> ops;
  int banks = 0;
  int strings = 0;
  bool hstr = false;
  std::vector<int> groups;                    // the set of each group index
  std::vector<std::uint64_t> mark;            // the set's epoch after this host's last own call on it
  std::vector<std::vector<int>> attached;     // its fast strings attached per group index
  std::vector<std::vector<int>> attached_id;  // ... and the set's string each was then (fstr index)
  std::vector<int> slot_set;                  // per string: its group's set (kNone: the host-rate string)
  std::vector<int> slot_fast;
  std::vector<long> slot_serial;  // per string: its attach's serial (Fuzz::serial; -1: the host-rate string)
  std::vector<const Str*> slot_key;  // per string: its CBString (a group's key, this host its fast side)
};
struct FastM {
  bool init = false;
  double fs = 0.0;
  std::vector<FOp> ops;
  int banks = 0, strings = 0, ports = 0, contacts = 0, junctions = 0, groups = 0;
  std::vector<int> str_id;   // fast string index -> fstr index
  std::vector<int> bank_id;  // fast bank index -> 0 the hammer, 1 the soft bank
};
struct GroupM {
  bool init = false;
  int fast = kNone;  // >= 0: that set's fast cluster; kNone: none; -2 - h: host h
  int K = 1, total = 0, dash = 0;
};

struct Stats {
  long sequences = 0, ops = 0, steps = 0, accepted = 0, refused = 0, prepare_ok = 0, prepare_refused = 0,
       clean = 0, twins = 0, retaken = 0, twin_steps = 0, k1 = 0, k1_steps = 0;
  long foreign = 0, attaches = 0, carried = 0;  // lists not the host's own; attaches checked, carrying
  long again = 0, full = 0, forgot = 0;  // attaches refused: a string listed, no room; states forgotten
  double t3 = 0.0, k1_dev = 0.0;
  // The threaded case: the hosts' jobs, the bindings, what the prepare() calls met, and the pool's counts.
  long jobs = 0;             ///< jobs of one sample
  long binds = 0;            ///< hosts bound to the pool
  long rebuilt = 0;          ///< prepare() calls of a bound host that built its plan again
  long met_worker = 0;       ///< prepare() calls of a bound host with a worker still in its last job
  long staged = 0;           ///< known efforts staged for a job
  long worker_jobs = 0;      ///< jobs the workers entered
  long worker_units = 0;     ///< units they ran
  long straggles = 0;        ///< claims held until the next job or a quiesce()
  long straggler_units = 0;  ///< units run after such a hold: must stay 0
};

/// The threaded case's pool: the hooked spin policy, whose switch points the seeded controls act at.
using JobWait = bdsmtest::pool::HookedSpinWait;
using JobPool = bdsmtest::pool::TestPool<JobWait>;

std::vector<double> audit_of(const bdsm::ClusterAudit& a) {
  return {a.dissipated,
          a.ext_work,
          a.constraint_work,
          a.contact_dissipated,
          a.contact_actual_dissipated,
          a.contact_actual_dissipated_min,
          a.gross_work,
          a.prediction_error,
          a.high_band_dissipated,
          a.damper_dissipated,
          a.parametric_work};
}
void put_bank(std::vector<double>& v, const Bank& b) {
  for (int n = 0; n < b.modes(); ++n) {
    v.push_back(b.position(n));
    v.push_back(b.velocity(n));
  }
}
void copy_bank(Bank& to, const Bank& from) {
  for (int n = 0; n < from.modes(); ++n) to.set_state(n, from.position(n), from.velocity(n));
}
bool same(const std::vector<double>& a, const std::vector<double>& b) {
  return a.size() == b.size() && std::memcmp(a.data(), b.data(), a.size() * sizeof(double)) == 0;
}
/// Where a and b first differ (for the failure's text).
std::string first_difference(const std::vector<double>& a, const std::vector<double>& b) {
  if (a.size() != b.size()) return "sizes " + std::to_string(a.size()) + " and " + std::to_string(b.size());
  for (std::size_t i = 0; i < a.size(); ++i)
    if (std::memcmp(&a[i], &b[i], sizeof(double)) != 0) {
      char buf[320];
      std::snprintf(buf, sizeof buf, "at %zu of %zu: %.17g and %.17g", i, a.size(), a[i], b[i]);
      return buf;
    }
  return "nowhere";
}
int holder_index(const World& w, const Cl* c) {
  if (c == nullptr) return kNone;
  for (int h = 0; h < kHosts; ++h)
    if (c == &w.host[h]) return h;
  for (int f = 0; f < kSets; ++f)
    if (c == &w.fast[f]) return 10 + f;
  return -100;
}
/// The configuration: every cluster's flags and sample time, every group's holder and list.
std::vector<double> config_of(const World& w) {
  std::vector<double> v;
  for (const Cl& c : w.host) {
    v.insert(v.end(), {double(c.initialized()), double(c.prepared()), double(c.substep_groups()),
                       double(c.owned_by_host()), double(c.sample_time()), double(c.contacts())});
  }
  for (const Cl& c : w.fast) {
    v.insert(v.end(), {double(c.initialized()), double(c.prepared()), double(c.substep_groups()),
                       double(c.owned_by_host()), double(c.sample_time()), double(c.contacts())});
  }
  for (const Group& g : w.group) {
    v.insert(v.end(), {double(g.initialized()), double(g.strings()), double(holder_index(w, g.holder())),
                       double(g.substeps())});
    for (int k = 0; k < g.strings(); ++k)
      v.insert(v.end(), {double(g.string(k).fast), double(g.string(k).outer)});
  }
  return v;
}
void put_records(std::vector<double>& v, const Group& g) {
  for (int k = 0; k < g.strings(); ++k) {
    const bdsm::SubstepString<double>& st = g.string(k);
    v.insert(v.end(), {st.slow.u_b, st.slow.v_b, st.vhat, st.vhat_prev});
  }
}
/// Every state: the configuration, every bank, every group's records, every contact, the dashpots.
std::vector<double> state_of(World& w) {
  std::vector<double> v = config_of(w);
  for (int h = 0; h < kHosts; ++h) {
    put_bank(v, w.board[h][0]);
    put_bank(v, w.board[h][1]);
    put_bank(v, w.hstr[h].bank());
    const std::vector<double> a = audit_of(w.host[h].last_audit());
    v.insert(v.end(), a.begin(), a.end());
  }
  for (int f = 0; f < kSets; ++f) {
    put_bank(v, w.hammer[f]);
    put_bank(v, w.soft[f]);
    for (int k = 0; k <= w.nstr[f]; ++k) {
      put_bank(v, w.fstr[f][k].bank());
      v.push_back(w.fstr[f][k].dashpot());
    }
    for (int c = 0; c < w.fast[f].contacts(); ++c) v.push_back(w.fast[f].contact_state(c).compression);
    put_records(v, w.group[f]);
  }
  return v;
}

// ------------------------------------------------------------------ a sequence

struct Fuzz {
  SetSpec spec[kSets];
  int hosts = kHosts;
  int nsets = kSets;  // the sets in use (the others' groups are never initialized)
  Rng rng;
  std::uint64_t seed;
  /// The threaded case: the pool the world's hosts run their jobs on (null: they step serially), its
  /// participants and the count they were drawn up to, the jobs' own draws (so that a seed's sequence is
  /// the serial case's), the blocks opened, and the watchdog that reports the pool if a job hangs. Declared
  /// before the world, which leaves it first.
  std::unique_ptr<JobPool> pool;
  int participants = 1;
  int max_participants = 1;
  Rng job_rng{0};
  std::uint64_t block = 0;
  std::unique_ptr<bdsmtest::Watchdog> watchdog;
  std::unique_ptr<World> real, mirror;
  HostM hm[kHosts];
  FastM fm[kSets];
  GroupM gm[kSets];
  std::uint64_t epoch[kSets] = {};
  // Where a twin can start from the host's state: banks set, cleared or carved since they last
  // stepped (their cached flows recomputed from their state), lists attached since their group last
  // stepped, fast clusters not stepped since their init().
  bool canon_board[kHosts][2] = {}, canon_hstr[kHosts] = {}, canon_hammer[kSets] = {}, canon_soft[kSets] = {},
       canon_fstr[kSets][kStrMax] = {};
  bool list_fresh[kSets] = {}, contacts_fresh[kSets] = {};
  bool group_stepped[kSets] =
      {};  // the group stepped since its init(): a twin then checks a list attached again
  // Each group's list as the accepted calls built it: per entry the host whose attach made it, the
  // attach's serial and its fast string. prepare() takes a list only if it is exactly the host's own
  // attaches (Cluster::add_substep_group), whatever its order or numbering.
  struct Entry {
    int host;
    long serial;
    const Str* key;  // the fast string (a host as the group's fast cluster: the string of its slot)
  };
  std::vector<Entry> list[kSets];
  long serial = 0;
  // Each group's held state per fast string (substep.hpp), recorded when a list is emptied: an attach
  // of the string takes it, one of a string the group has not had since its init() starts at rest.
  // The strings the group has an entry for (at most kMaxStrings, each once): an attach of a string new
  // to the group takes one no string had, else one whose string the fast cluster no longer holds (and
  // forgets that string's held state), else is refused.
  struct Held {
    const Str* key;
    double v[6];
  };
  std::vector<Held> rec[kSets];
  std::vector<const Str*> keyed[kSets];
  /// Fast clusters built with their strings in a random order now and then (renumbered by init()).
  bool renumber = false;
  struct Twin {
    std::unique_ptr<World> w, k1;
    std::uint32_t sets = 0;
    int k1_contact0[kSets] = {};
    int k1_hammer[kSets] = {};
    double k1_peak = 0.0, k1_dev = 0.0, k1_dpeak = 0.0, k1_ddev = 0.0;
    int steps = 0;
  } twin[kHosts];
  double prev_gross[kHosts] = {};
  Stats& st;
  std::string fail;
  std::string note;  // why the last twin did not build
  int op = 0;
  const char* what = "";
  bool trace = std::getenv("BDSM_SUBSTEP_FUZZ_TRACE") != nullptr;

  /// A sequence of seed s, its counts added to `stats`; numbered_anew: `renumber`; max_p above 1: the world's
  /// hosts step in jobs on a pool of 2 to max_p participants, by the seed (the threaded case).
  Fuzz(std::uint64_t s, Stats& stats, bool numbered_anew = false, int max_p = 1)
      : rng{s * 0x2545f4914f6cdd1dULL + 1},
        seed(s),
        participants(max_p > 1 ? 2 + static_cast<int>(s % static_cast<std::uint64_t>(max_p - 1)) : 1),
        max_participants(max_p),
        st(stats) {
    renumber = numbered_anew;
    if (participants > 1) {
      job_rng.s = s * 0x9e3779b97f4a7c15ULL + 7;
      JobPool::Options o;
      o.workers = participants - 1;
      o.controls = bdsmtest::pool::all_controls(s * 7919 + 3);
      o.controls.straggle = 0.33;
      pool = std::make_unique<JobPool>(o);
      watchdog = std::make_unique<bdsmtest::Watchdog>("the threaded configuration fuzz",
                                                      [this](std::FILE* f) { pool->dump(f); });
    }
    for (SetSpec& p : spec) {
      static const int notes[] = {84, 89, 96, 100};
      p.note = notes[rng.below(4)];
      p.unison = 1 + rng.below(3);
      static const int ks[] = {1, 2, 2, 4};
      p.K = ks[rng.below(4)];
      p.damped = rng.chance(0.5);
    }
    hosts = 2 + rng.below(2);
    nsets = 1 + rng.below(kSets);
    real = std::make_unique<World>(spec, participants);
    mirror = std::make_unique<World>(spec);
    for (int h = 0; h < kHosts; ++h) canon_board[h][0] = canon_board[h][1] = canon_hstr[h] = true;
    for (int f = 0; f < kSets; ++f) {
      canon_hammer[f] = canon_soft[f] = list_fresh[f] = contacts_fresh[f] = true;
      for (bool& b : canon_fstr[f]) b = true;
    }
  }

  /// The pool's counts, once no worker is in a job.
  ~Fuzz() {
    if (pool == nullptr) return;
    pool->quiesce();
    using bdsmtest::pool::Counts;
    st.worker_jobs += static_cast<long>(pool->workers_sum(&Counts::jobs));
    st.worker_units += static_cast<long>(pool->workers_sum(&Counts::units));
    st.straggles += static_cast<long>(pool->workers_sum(&Counts::straggles));
    st.straggler_units += static_cast<long>(pool->workers_sum(&Counts::straggler_units));
  }
  Fuzz(const Fuzz&) = delete;
  Fuzz& operator=(const Fuzz&) = delete;

  bool expect(bool ok, const std::string& msg) {
    if (!ok && fail.empty()) {
      fail = "seed " + std::to_string(seed);
      if (pool != nullptr)
        fail += " at P = " + std::to_string(participants) +
                " (BDSM_P3_MAX_P=" + std::to_string(max_participants) + ")";
      fail += ", call " + std::to_string(op) + " (" + what + "): " + msg;
    }
    return ok;
  }
  static bool documented(Status s, std::initializer_list<Status> allowed) {
    return std::find(allowed.begin(), allowed.end(), s) != allowed.end();
  }
  /// A refused call: the configuration is as it was, the mirror does not get it.
  void refused(const std::vector<double>& before) {
    ++st.refused;
    expect(same(config_of(*real), before), "a refused call changed the configuration");
  }

  // ---------------------------------------------------------------- hosts

  void host_init(int h, bool bad) {
    what = bad ? "host init(), a bad capacity" : "host init()";
    Status r[2];
    int i = 0;
    for (World* w : {real.get(), mirror.get()}) {
      Cl::Capacity cap = host_cap(w->participants);
      if (bad) cap.banks = -1;
      w->host[h].quiesce();  // a bound host's arena: no worker may still read what was carved from it
      w->host_arena[h]->reset();
      r[i++] = w->host[h].init(*w->host_arena[h], cap, kFs);
      w->hook[h] = Hook{};
    }
    expect(r[0] == (bad ? Status::invalid_argument : Status::ok) && r[1] == r[0], "init()'s status");
    hm[h] = HostM{};
    hm[h].init = r[0] == Status::ok;
    drop_twin(h);
  }
  void host_add_bank(int h, int j) {
    what = "host add_bank";
    const std::vector<double> before = config_of(*real);
    const int want = hm[h].init && hm[h].banks < host_cap().banks ? hm[h].banks : -1;
    const int r = real->host[h].add_bank(&real->board[h][j]);
    expect(r == want, "add_bank's index");
    if (r < 0) return refused(before);
    expect(mirror->host[h].add_bank(&mirror->board[h][j]) == r, "the mirror's add_bank");
    hm[h].ops.push_back(HOp{HOp::bank, j});
    ++hm[h].banks;
    accepted_on_host(h);
  }
  void host_add_string(int h) {
    what = "host add_string";
    const std::vector<double> before = config_of(*real);
    const double w = rng.uniform(0.2, 1.0);
    const int bank = rng.below(2);
    const int want = hm[h].init && hm[h].strings < kSlots && bank < hm[h].banks ? hm[h].strings : -1;
    const int r = real->host[h].add_string(&real->hstr[h], bank, 0, w);
    expect(r == want, "add_string's index");
    if (r < 0) return refused(before);
    expect(mirror->host[h].add_string(&mirror->hstr[h], bank, 0, w) == r, "the mirror's add_string");
    hm[h].ops.push_back(HOp{HOp::string, bank, 0, 0, w});
    hm[h].hstr = true;
    new_slot(h, kNone, kNone);
    accepted_on_host(h);
  }
  void new_slot(int h, int set, int fast) {
    const int s = hm[h].strings++;
    hm[h].slot_set.push_back(set);
    hm[h].slot_fast.push_back(fast);
    hm[h].slot_serial.push_back(set == kNone ? -1L : serial);
    hm[h].slot_key.push_back(set == kNone ? &real->hstr[h] : key_of(set, fast));
    for (World* w : {real.get(), mirror.get()}) w->hook[h].str[s] = hook_string(*w, h, set, fast);
  }
  Str* hook_string(World& w, int h, int set, int fast) {
    if (set == kNone) return &w.hstr[h];
    const int f = gm[set].fast;
    if (f < 0 || fast < 0 || fast >= static_cast<int>(fm[f].str_id.size())) return nullptr;
    return &w.fstr[f][fm[f].str_id[static_cast<std::size_t>(fast)]];
  }
  void accepted_on_host(int h) {
    ++st.accepted;
    drop_twin(h);  // unprepared: the next prepare() builds its twin again
  }
  void add_group(int h, int g) {
    what = "add_substep_group";
    const std::vector<double> before = config_of(*real);
    const Group& G = real->group[g];
    const bool mine = std::find(hm[h].groups.begin(), hm[h].groups.end(), g) != hm[h].groups.end();
    const bool other = G.holder() != nullptr && G.holder() != &real->host[h];
    const int n = static_cast<int>(hm[h].groups.size());
    const int want = hm[h].init && n < host_cap().substep_groups && gm[g].init && !mine && !other ? n : -1;
    const std::vector<Held> entries = entries_of(g);
    const int r = real->host[h].add_substep_group(&real->group[g]);
    expect(r == want, "add_substep_group's index (a group already this cluster's or another's: -1)");
    if (r < 0) return refused(before);
    emptied(g, entries);
    expect(mirror->host[h].add_substep_group(&mirror->group[g]) == r, "the mirror's add_substep_group");
    hm[h].ops.push_back(HOp{HOp::group, g});
    hm[h].groups.push_back(g);
    hm[h].mark.push_back(++epoch[g]);
    hm[h].attached.emplace_back();
    hm[h].attached_id.emplace_back();
    list_fresh[g] = true;
    accepted_on_host(h);
  }
  [[nodiscard]] int string_id(int g, int fast) const {  // the fstr index of fast string `fast` now
    const int f = gm[g].fast;
    return f >= 0 && fast >= 0 && fast < static_cast<int>(fm[f].str_id.size())
               ? fm[f].str_id[static_cast<std::size_t>(fast)]
               : kNone;
  }
  [[nodiscard]] int fast_strings(int g) const {  // the strings of the group's fast cluster
    const int f = gm[g].fast;
    if (f >= 0) return fm[f].init ? fm[f].strings : 0;
    if (f <= -2) return hm[-2 - f].init ? hm[-2 - f].strings : 0;
    return 0;
  }
  static void held_of(const bdsm::SubstepString<double>& e, double* v) {
    const double x[6] = {e.vhat, e.vhat_prev, e.vrun, e.slow.u_b, e.slow.v_b, e.slow.v_b_now};
    std::memcpy(v, x, sizeof x);
  }
  /// Group g's entries with their strings (the model's) and held states (the group's), before a call
  /// that may empty its list.
  std::vector<Held> entries_of(int g) {
    const Group& G = real->group[g];
    expect(static_cast<int>(list[g].size()) == G.strings(), "the model's list of a group");
    std::vector<Held> e;
    for (int k = 0; k < G.strings() && k < static_cast<int>(list[g].size()); ++k) {
      Held x{list[g][static_cast<std::size_t>(k)].key, {}};
      held_of(G.string(k), x.v);
      e.push_back(x);
    }
    return e;
  }
  /// Group g's list emptied by an accepted add_substep_group (a host's or a fast cluster's): the held
  /// states of its strings, as they were, are what their next attaches take.
  void emptied(int g, const std::vector<Held>& entries) {
    for (const Held& x : entries) {
      if (x.key == nullptr) continue;
      auto it = std::find_if(rec[g].begin(), rec[g].end(), [&](const Held& y) { return y.key == x.key; });
      if (it != rec[g].end())
        *it = x;
      else
        rec[g].push_back(x);
    }
    list[g].clear();
  }
  /// The group's init() (any not refused): its list emptied and every string's held state forgotten.
  void forgotten(int g) {
    list[g].clear();
    rec[g].clear();
    keyed[g].clear();
  }
  /// The fast string `fast` of group g's fast cluster now (a host as the fast cluster: the string of
  /// its slot `fast`), or nullptr.
  [[nodiscard]] const Str* key_of(int g, int fast) const {
    const int f = gm[g].fast;
    if (f <= -2) {
      const HostM& m = hm[-2 - f];
      return m.init && fast >= 0 && fast < m.strings ? m.slot_key[static_cast<std::size_t>(fast)] : nullptr;
    }
    if (f < 0 || fast < 0 || fast >= static_cast<int>(fm[f].str_id.size())) return nullptr;
    return &real->fstr[f][fm[f].str_id[static_cast<std::size_t>(fast)]];
  }
  /// String o is one of group g's fast cluster's strings now.
  [[nodiscard]] bool fast_holds(int g, const Str* o) const {
    for (int i = 0; i < fast_strings(g); ++i)
      if (key_of(g, i) == o) return true;
    return false;
  }
  /// Whether group g has an entry for an attach of `key` (substep.hpp): its own, else one no string
  /// had (fewer than kMaxStrings strings keyed), else one whose string is neither in the list nor
  /// held by the fast cluster: `gone`, the strings one of which the attach forgets (taken()).
  bool room(int g, const Str* key, std::vector<const Str*>& gone) const {
    gone.clear();
    if (std::find(keyed[g].begin(), keyed[g].end(), key) != keyed[g].end()) return true;
    if (keyed[g].size() < static_cast<std::size_t>(Group::kMaxStrings)) return true;
    for (const Str* o : keyed[g]) {
      bool listed = false;
      for (const Entry& e : list[g]) listed = listed || e.key == o;
      if (!listed && !fast_holds(g, o)) gone.push_back(o);
    }
    return !gone.empty();
  }
  /// Group g's entries after an accepted attach of `key` that needed room from one of `gone`: that
  /// string's entry is the attached string's now, its held state forgotten.
  void taken(int g, const Str* key, const std::vector<const Str*>& gone) {
    if (std::find(keyed[g].begin(), keyed[g].end(), key) != keyed[g].end()) return;
    if (!gone.empty()) {
      const Group& G = real->group[g];
      int lost = 0;
      for (const Str* o : gone) {
        bool kept = false;
        for (int j = 0; j < Group::kMaxStrings; ++j) kept = kept || G.string(j).key == o;
        if (kept) continue;
        ++lost;
        keyed[g].erase(std::find(keyed[g].begin(), keyed[g].end(), o));
        auto it = std::find_if(rec[g].begin(), rec[g].end(), [&](const Held& y) { return y.key == o; });
        if (it != rec[g].end()) rec[g].erase(it);
      }
      expect(lost == 1,
             "an attach that needs room takes the entry of one string the fast cluster no longer holds");
      ++st.forgot;
    }
    keyed[g].push_back(key);
  }
  /// Host h's accepted attach of `key` to group g: the entry is h's, for that string, which the list
  /// holds once; the group's entries are one for each string it keeps (keyed); the entry holds the
  /// string's held state as its list was last emptied, or rest for a string the group keeps none of
  /// (new to it since its init(), or forgotten: taken()).
  void attached_entry(int h, int g, const Str* key) {
    bool dup = false;
    for (const Entry& e : list[g]) dup = dup || e.key == key;
    expect(key != nullptr && !dup, "an attached string, once in its list");
    list[g].push_back(Entry{h, ++serial, key});
    if (key == nullptr) return;
    const Group& G = real->group[g];
    const bdsm::SubstepString<double>& e = G.string(G.strings() - 1);
    expect(e.key == key && e.by == &real->host[h], "an attached entry's string and cluster");
    std::vector<const Str*> keys;
    for (int j = 0; j < Group::kMaxStrings; ++j)
      if (G.string(j).key != nullptr) keys.push_back(G.string(j).key);
    std::vector<const Str*> kept = keyed[g];
    std::sort(keys.begin(), keys.end(), std::less<>());
    std::sort(kept.begin(), kept.end(), std::less<>());
    expect(keys == kept, "a group's entries: one for each string it keeps a held state of");
    double want[6] = {};
    for (const Held& x : rec[g])
      if (x.key == key) std::memcpy(want, x.v, sizeof want);
    double got[6];
    held_of(e, got);
    ++st.attaches;
    bool moving = false;
    for (double x : want) moving = moving || x != 0.0;
    st.carried += moving ? 1 : 0;
    expect(std::memcmp(want, got, sizeof want) == 0,
           "an attach takes the string's own held state, or rest (substep.hpp)");
  }
  void attach(int h, int gi, int fast) {
    what = "add_substep_string";
    const std::vector<double> before = config_of(*real);
    const double w = rng.chance(0.5) ? 1.0 : rng.uniform(0.2, 1.0);
    const int bank = rng.below(2);
    const int n = static_cast<int>(hm[h].groups.size());
    int want = -1;
    std::vector<const Str*> gone;
    if (hm[h].init && gi >= 0 && gi < n && hm[h].strings < kSlots && bank < hm[h].banks) {
      const int g = hm[h].groups[static_cast<std::size_t>(gi)];
      const Group& G = real->group[g];
      const Str* key = key_of(g, fast);
      bool listed = false;  // the fast index (substep.hpp: each once)
      for (int k = 0; k < G.strings(); ++k) listed = listed || G.string(k).fast == fast;
      bool again = false;  // the string, under any index (a list holds a string once)
      for (const Entry& e : list[g]) again = again || (key != nullptr && e.key == key);
      const bool other = G.holder() != nullptr && G.holder() != &real->host[h];
      if (gm[g].init && !other && G.strings() < Group::kMaxStrings && fast >= 0 && fast < fast_strings(g) &&
          key != nullptr && !listed) {
        const bool fits = room(g, key, gone);
        if (!again && fits) want = hm[h].strings;
        st.again += again ? 1 : 0;
        st.full += !again && !fits ? 1 : 0;
      }
    }
    const int r = real->host[h].add_substep_string(gi, fast, bank, 0, w);
    expect(r == want,
           "add_substep_string's index (a group not initialized or another's, a string the list holds, no "
           "entry but a held string's: -1)");
    if (r < 0) return refused(before);
    expect(mirror->host[h].add_substep_string(gi, fast, bank, 0, w) == r, "the mirror's add_substep_string");
    const int g = hm[h].groups[static_cast<std::size_t>(gi)];
    hm[h].ops.push_back(HOp{HOp::sub, gi, fast, bank, w});
    hm[h].attached[static_cast<std::size_t>(gi)].push_back(fast);
    hm[h].attached_id[static_cast<std::size_t>(gi)].push_back(string_id(g, fast));
    ++epoch[g];
    ++hm[h].mark[static_cast<std::size_t>(gi)];
    taken(g, key_of(g, fast), gone);
    attached_entry(h, g, key_of(g, fast));
    new_slot(h, g, fast);
    accepted_on_host(h);
  }
  void attach_all(int h, int gi) {
    if (gi < 0 || gi >= static_cast<int>(hm[h].groups.size())) return;
    const int g = hm[h].groups[static_cast<std::size_t>(gi)];
    std::vector<int> order;
    for (int k = 0; k < std::max(1, fast_strings(g)); ++k) order.push_back(k);
    for (std::size_t k = order.size(); k > 1; --k)
      std::swap(order[k - 1], order[static_cast<std::size_t>(rng.below(static_cast<int>(k)))]);
    for (int k : order) attach(h, gi, k);
  }
  void runs(int h) {
    what = "set_string_runs";
    const bool on = rng.chance(0.5);
    const Status r = real->host[h].set_string_runs(on);
    expect(r == Status::ok && mirror->host[h].set_string_runs(on) == r, "set_string_runs on a host");
    hm[h].ops.push_back(HOp{HOp::runs, on ? 1 : 0});
    accepted_on_host(h);
  }
  /// A sync of host h carried the held flows of the groups it holds: a fresh twin would not start
  /// there to the bit (the carries' rounding), only a twin that went through them.
  void carried(int h) {
    for (int g : hm[h].groups)
      if (real->group[g].holder() == &real->host[h]) list_fresh[g] = false;
  }
  void sync(int h) {
    what = "sync_boundaries";
    carried(h);
    real->host[h].sync_boundaries();
    mirror->host[h].sync_boundaries();
    if (twin[h].w) twin[h].w->host[h].sync_boundaries();
    if (twin[h].k1) twin[h].k1->host[h].sync_boundaries();
  }

  /// The configuration of host h was built without interference: each group initialized on a fast
  /// cluster of the sets (one each), no call on it since the host added it but the host's own
  /// attaches, which cover the fast cluster's strings, held by no other cluster.
  [[nodiscard]] bool clean(int h) const {
    if (!hm[h].init) return false;
    std::uint32_t seen = 0;
    for (std::size_t gi = 0; gi < hm[h].groups.size(); ++gi) {
      const int g = hm[h].groups[gi];
      const int f = gm[g].fast;
      if (!gm[g].init || f < 0 || (seen & (1u << f)) != 0) return false;
      seen |= 1u << f;
      if (hm[h].mark[gi] != epoch[g]) return false;
      const Group& G = real->group[g];
      if (G.holder() != nullptr && G.holder() != &real->host[h]) return false;
      if (real->fast[f].owned_by_host() && G.holder() != &real->host[h]) return false;
      // The host's attaches cover the fast cluster's strings once each, each still the string it was.
      std::vector<int> a = hm[h].attached[gi];
      std::sort(a.begin(), a.end());
      if (!fm[f].init || static_cast<int>(a.size()) != fm[f].strings) return false;
      for (int k = 0; k < fm[f].strings; ++k)
        if (a[static_cast<std::size_t>(k)] != k) return false;
      for (std::size_t k = 0; k < hm[h].attached[gi].size(); ++k)
        if (hm[h].attached_id[gi][k] != string_id(g, hm[h].attached[gi][k])) return false;
    }
    return true;
  }
  void describe(int h) const {
    std::printf("  host %d:", h);
    for (const HOp& o : hm[h].ops) std::printf(" [%d %d %d %d %.3g]", int(o.k), o.a, o.b, o.c, o.w);
    std::printf("\n");
    for (int g : hm[h].groups) {
      const GroupM& n = gm[g];
      std::printf("  group %d: fast %d K %d total %d dash %d held by %d; ", g, n.fast, n.K, n.total, n.dash,
                  holder_index(*real, real->group[g].holder()));
      if (n.fast >= 0)
        std::printf("set %d: note %d unison %d K %d %s, fast ops", n.fast, spec[n.fast].note,
                    spec[n.fast].unison, spec[n.fast].K, spec[n.fast].damped ? "damped" : "undamped");
      if (n.fast >= 0)
        for (const FOp& o : fm[n.fast].ops) std::printf(" [%d %d %d]", int(o.k), o.a, o.b);
      std::printf("\n");
    }
  }
  /// The twin can start where host h is (the header comment).
  [[nodiscard]] bool comparable(int h) const {
    if (!canon_board[h][0] || !canon_board[h][1] || (hm[h].hstr && !canon_hstr[h])) return false;
    for (int g : hm[h].groups) {
      const int f = gm[g].fast;
      if (f < 0 || !list_fresh[g] || !contacts_fresh[f] || !canon_hammer[f] || !canon_soft[f]) return false;
      for (int k = 0; k < kStrMax; ++k)
        if (!canon_fstr[f][k]) return false;
    }
    return true;
  }
  [[nodiscard]] std::uint32_t sets_of(int h) const {
    std::uint32_t s = 0;
    for (int g : hm[h].groups)
      if (gm[g].fast >= 0) s |= 1u << gm[g].fast;
    return s;
  }

  /// Every group of host h has exactly h's own attaches as its list (the model's), whatever their
  /// order: prepare() refuses any other (another cluster's attaches since, in any order or numbering,
  /// or the group's init() since).
  [[nodiscard]] bool own_lists(int h) const {
    for (int g : hm[h].groups) {
      std::vector<long> mine, listed;
      for (int k = 0; k < hm[h].strings; ++k)
        if (hm[h].slot_set[static_cast<std::size_t>(k)] == g)
          mine.push_back(hm[h].slot_serial[static_cast<std::size_t>(k)]);
      for (const Entry& e : list[g]) {
        if (e.host != h) return false;
        listed.push_back(e.serial);
      }
      std::sort(mine.begin(), mine.end());
      std::sort(listed.begin(), listed.end());
      if (mine != listed) return false;
    }
    return true;
  }
  void prepare(int h) {
    what = "prepare";
    const bool cl = clean(h);
    const bool again = real->host[h].prepared() && twin[h].w;  // the same configuration prepared again
    const bool own = own_lists(h);
    const std::vector<double> before = config_of(*real);
    const bool bound = real->host[h].executor_bound();
    if (bound && pool->worker_inside()) ++st.met_worker;
    const Status r = real->host[h].prepare();
    if (bound) expect(pool->quiesced(), "prepare() of a bound host returned without quiescing the pool");
    if (bound && r == Status::ok) ++st.rebuilt;
    expect(documented(r, {Status::ok, Status::not_ready, Status::invalid_argument, Status::unstable}),
           "prepare()'s status");
    if (hm[h].init && !own) {
      ++st.foreign;
      expect(r != Status::ok, "prepare() took a list that is not exactly its own attaches");
    }
    expect(mirror->host[h].prepare() == r, "the mirror's prepare()");
    if (again && r == Status::ok) {  // the twin, which went through the same calls, prepares again too
      ++st.prepare_ok;
      expect(twin[h].w->host[h].prepare() == Status::ok, "the twin's prepare() again");
      if (twin[h].k1 && twin[h].k1->host[h].prepare() != Status::ok) end_k1(h);
      return;
    }
    drop_twin(h);
    if (r == Status::ok) {
      ++st.prepare_ok;
    } else {
      ++st.prepare_refused;
      std::vector<double> after = config_of(*real);
      expect(same(after, before), "a refused prepare() changed the configuration");
    }
    if (r != Status::ok && !cl) return;
    if (cl) ++st.clean;
    std::unique_ptr<World> t;
    const Status tr = build_twin(h, t);
    if (r == Status::ok)
      expect(tr == Status::ok,
             "a configuration prepare() took does not prepare fresh: " + std::to_string(int(tr)));
    if (cl)
      expect(tr == r, "a clean configuration prepares as its twin: " + std::to_string(int(r)) + " vs " +
                          std::to_string(int(tr)) + " " + note);
    if (r != Status::ok || tr != Status::ok || !comparable(h)) return;
    twin[h].w = std::move(t);
    twin[h].sets = sets_of(h);
    twin[h].steps = 0;
    for (int g : hm[h].groups)
      if (group_stepped[g]) {
        ++st.retaken;
        break;
      }
    {
      std::vector<std::string> lab;
      const std::vector<double> pr = part_of(*real, h, &lab, false),
                                pt = part_of(*twin[h].w, h, nullptr, false);
      std::size_t i = 0;
      while (i < pr.size() && i < pt.size() && std::memcmp(&pr[i], &pt[i], sizeof(double)) == 0) ++i;
      expect(same(pr, pt), "the twin of host " + std::to_string(h) + " starts elsewhere, " +
                               first_difference(pr, pt) + " (" + (i < lab.size() ? lab[i] : "?") + ")");
    }
    if (trace) {
      std::printf("  twin of host %d:", h);
      for (const HOp& o : hm[h].ops) std::printf(" [%d %d %d %d]", int(o.k), o.a, o.b, o.c);
      for (int g : hm[h].groups)
        std::printf(" group %d on set %d (K %d, unison %d, %s)", g, gm[g].fast, spec[g].K, spec[g].unison,
                    spec[g].damped ? "damped" : "undamped");
      std::printf("\n");
    }
    ++st.twins;
    build_k1(h);
  }

  /// Host h's twin: a fresh world, host h, its groups and their fast clusters configured by their
  /// accepted calls, every state of theirs copied; its prepare() status, or a status no call returns
  /// (kReplayFailed) if a replayed call returned another index.
  Status build_twin(int h, std::unique_ptr<World>& t) {
    t = std::make_unique<World>(spec);
    World& w = *t;
    const std::uint32_t sets = sets_of(h);
    for (int g : hm[h].groups)
      if (!gm[g].init || gm[g].fast < 0) return Status::invalid_argument;  // no fresh twin: refused
    for (int f = 0; f < kSets; ++f) {
      if ((sets & (1u << f)) == 0) continue;
      // A fast cluster that is not initialized, or that took a group of its own: prepare() refuses it
      // (the twin would need that group's own fast side too).
      if (!fm[f].init || fm[f].groups > 0) return Status::invalid_argument;
      if (!replay_fast(w, f, w.fast[f])) return kReplayFailed;
    }
    for (int g : hm[h].groups)
      if (w.group[g].init(*w.group_arena[g], &w.fast[gm[g].fast], gm[g].K, gm[g].total, gm[g].dash) !=
          Status::ok)
        return kReplayFailed;
    w.host_arena[h]->reset();
    if (w.host[h].init(*w.host_arena[h], host_cap(), kFs) != Status::ok) return kReplayFailed;
    int banks = 0, strings = 0, groups = 0;
    for (const HOp& o : hm[h].ops) {
      int r = -1, want = -1;
      switch (o.k) {
        case HOp::bank:
          r = w.host[h].add_bank(&w.board[h][o.a]), want = banks++;
          break;
        case HOp::string:
          r = w.host[h].add_string(&w.hstr[h], o.a, 0, o.w), want = strings++;
          break;
        case HOp::group:
          r = w.host[h].add_substep_group(&w.group[o.a]), want = groups++;
          break;
        case HOp::sub:
          r = w.host[h].add_substep_string(o.a, o.b, o.c, 0, o.w), want = strings++;
          break;
        case HOp::runs:
          r = w.host[h].set_string_runs(o.a != 0) == Status::ok ? 0 : -1, want = 0;
          break;
      }
      if (r != want) {
        note = "host op " + std::to_string(int(o.k)) + " (" + std::to_string(o.a) + ", " +
               std::to_string(o.b) + ") returned " + std::to_string(r) + ", not " + std::to_string(want);
        return kReplayFailed;
      }
    }
    for (int s = 0; s < hm[h].strings; ++s) {
      w.hook[h].str[s] = hook_string(w, h, hm[h].slot_set[static_cast<std::size_t>(s)],
                                     hm[h].slot_fast[static_cast<std::size_t>(s)]);
      w.hook[h].c[s] = real->hook[h].c[s];
    }
    copy_states(w, h, sets, false);
    for (int g : hm[h].groups) bdsm::SubstepTestAccess::copy_held(w.group[g], real->group[g]);
    w.host[h].set_sample_time(real->host[h].sample_time());
    return w.host[h].prepare();
  }
  bool replay_fast(World& w, int f, Cl& c) {
    w.fast_arena[f]->reset();
    if (c.init(*w.fast_arena[f], fast_cap(), fm[f].fs) != Status::ok) return false;
    int banks = 0, strings = 0, ports = 0, contacts = 0, junctions = 0, groups = 0;
    for (const FOp& o : fm[f].ops) {
      int r = -1, want = -1;
      const std::span<const bdsm::Term> t(o.t, static_cast<std::size_t>(o.nt));
      switch (o.k) {
        case FOp::hammer:
          r = c.add_bank(&w.hammer[f]), want = banks++;
          break;
        case FOp::soft:
          r = c.add_bank(&w.soft[f]), want = banks++;
          break;
        case FOp::string:
          r = c.add_string(&w.fstr[f][o.a]), want = strings++;
          break;
        case FOp::attached:
          r = c.add_string(&w.fstr[f][o.a], 0, 0, 1.0), want = strings++;
          break;
        case FOp::bport:
          r = c.bank_port(o.a, o.b), want = ports++;
          break;
        case FOp::sport:
          r = c.string_port(o.a, o.b), want = ports++;
          break;
        case FOp::contact:
          r = c.add_contact(t, w.key[f].hammer.felt_law()), want = contacts++;
          break;
        case FOp::rigid:
          r = c.add_rigid(t), want = junctions++;
          break;
        case FOp::group:
          r = c.add_substep_group(&w.group[o.a]), want = groups++;
          break;
      }
      if (r != want) {
        note = "fast op " + std::to_string(int(o.k)) + " (" + std::to_string(o.a) + ", " +
               std::to_string(o.b) + ") returned " + std::to_string(r) + ", not " + std::to_string(want);
        return false;
      }
    }
    return true;
  }
  /// Every state of host h's world part into w: boards, its string, its sets' banks, strings,
  /// dashpots and contacts (host-rate key: the contacts at their places there).
  void copy_states(World& w, int h, std::uint32_t sets, bool k1) {
    for (int j = 0; j < 2; ++j) copy_bank(w.board[h][j], real->board[h][j]);
    copy_bank(w.hstr[h].bank(), real->hstr[h].bank());
    for (int f = 0; f < kSets; ++f) {
      if ((sets & (1u << f)) == 0) continue;
      copy_bank(w.hammer[f], real->hammer[f]);
      copy_bank(w.soft[f], real->soft[f]);
      for (int k = 0; k <= w.nstr[f]; ++k) {
        copy_bank(w.fstr[f][k].bank(), real->fstr[f][k].bank());
        (void)w.fstr[f][k].set_dashpot(real->fstr[f][k].dashpot());
      }
      for (int c = 0; c < real->fast[f].contacts(); ++c) {
        const double d = real->fast[f].contact_state(c).compression;
        if (k1)
          w.host[h].set_contact_compression(twin[h].k1_contact0[f] + c, d);
        else
          w.fast[f].set_contact_compression(c, d);
      }
    }
  }

  /// The host-rate key of host h at K = 1 (its fast sides attached to the host, ports and contacts
  /// mapped), when every group of the host runs at K = 1 and the fast strings are at rest.
  void build_k1(int h) {
    Twin& tw = twin[h];
    for (int g : hm[h].groups)
      if (gm[g].K != 1) return;
    // A string at rest relative to a held flow off its record's v_b (a held state its attach carried)
    // has no host-rate equal: the host-rate string's modes rest relative to v_b.
    for (int g : hm[h].groups)
      for (int k = 0; k < real->group[g].strings(); ++k)
        if (real->group[g].string(k).vhat != real->group[g].string(k).slow.v_b) return;
    for (int f = 0; f < kSets; ++f) {
      if ((tw.sets & (1u << f)) == 0) continue;
      for (int k = 0; k <= real->nstr[f]; ++k) {
        const Bank& b = real->fstr[f][k].bank();
        for (int n = 0; n < b.modes(); ++n)
          if (b.position(n) != 0.0 || b.velocity(n) != 0.0) return;
      }
    }
    auto k = std::make_unique<World>(spec);
    Cl& c = k->host[h];
    k->host_arena[h]->reset();
    if (c.init(*k->host_arena[h], host_cap(), kFs) != Status::ok) return;
    int s = 0;
    for (const HOp& o : hm[h].ops) {
      switch (o.k) {
        case HOp::bank:
          (void)c.add_bank(&k->board[h][o.a]);
          break;
        case HOp::string:
          (void)c.add_string(&k->hstr[h], o.a, 0, o.w), ++s;
          break;
        case HOp::group:
          break;
        case HOp::sub: {
          const int g = hm[h].groups[static_cast<std::size_t>(o.a)];
          const int f = gm[g].fast;
          if (c.add_string(&k->fstr[f][fm[f].str_id[static_cast<std::size_t>(o.b)]], o.c, 0, o.w) != s)
            return;
          ++s;
          break;
        }
        case HOp::runs:
          (void)c.set_string_runs(o.a != 0);
          break;
      }
    }
    for (int g : hm[h].groups) {
      const int f = gm[g].fast;
      std::vector<int> port;  // the fast cluster's port id -> the host's
      int bank0 = -1;
      for (const FOp& o : fm[f].ops) {
        switch (o.k) {
          case FOp::hammer:
            bank0 = c.add_bank(&k->hammer[f]);
            break;
          case FOp::string:
            break;  // attached above, in the host's string order
          case FOp::bport:
            port.push_back(c.bank_port(bank0, o.b));
            break;
          case FOp::sport: {
            int at = -1;
            for (int q = 0; q < hm[h].strings; ++q)
              if (hm[h].slot_set[static_cast<std::size_t>(q)] == g &&
                  hm[h].slot_fast[static_cast<std::size_t>(q)] == o.a)
                at = q;
            port.push_back(c.string_port(at, o.b));
            break;
          }
          case FOp::contact: {
            bdsm::Term t[3];
            for (int i = 0; i < o.nt; ++i)
              t[i] = bdsm::Term{port[static_cast<std::size_t>(o.t[i].port)], o.t[i].coeff};
            const int ci = c.add_contact(std::span<const bdsm::Term>(t, static_cast<std::size_t>(o.nt)),
                                         k->key[f].hammer.felt_law());
            if (ci < 0) return;
            break;
          }
          default:
            return;  // a soft bank, a spare string, a junction or a group: not a valid fast side
        }
      }
      tw.k1_hammer[f] = bank0;
    }
    // Contacts come in each fast cluster's order: the first's index there is k1_contact0.
    int ci = 0;
    for (int g : hm[h].groups) {
      tw.k1_contact0[gm[g].fast] = ci;
      ci += fm[gm[g].fast].contacts;
    }
    for (int q = 0; q < hm[h].strings; ++q) {
      const int set = hm[h].slot_set[static_cast<std::size_t>(q)];
      k->hook[h].str[q] = set == kNone
                              ? &k->hstr[h]
                              : &k->fstr[gm[set].fast][fm[gm[set].fast].str_id[static_cast<std::size_t>(
                                    hm[h].slot_fast[static_cast<std::size_t>(q)])]];
      k->hook[h].c[q] = real->hook[h].c[q];
    }
    copy_states(*k, h, tw.sets, true);
    c.set_sample_time(real->host[h].sample_time());
    if (c.prepare() != Status::ok) return;
    tw.k1 = std::move(k);
    tw.k1_peak = tw.k1_dev = tw.k1_dpeak = tw.k1_ddev = 0.0;
    ++st.k1;
  }
  void end_k1(int h) {
    Twin& tw = twin[h];
    if (!tw.k1) return;
    // Against the peaks, at least 10 um/s and 1 um. K = 1 renders ADR-0001's step to the contact
    // solves' agreement, not to rounding (kSubstepRelTol, kContactRelTol): at a contact's onset, in a
    // window of a few steps, the forces (newtons) agree to about 1e-12 of their peak while the board
    // has hardly moved (1 um/s), and their difference moves it by up to 4e-17 m/s (regression seeds
    // 2061582, 2703577, 2775910, 2947766: 3.8e-11 of a 1 um/s floor). Over the million sequences
    // 2000001-3000000 the worst is 3.8e-12 of this floor; 1 um/s at most on the compressions.
    const double rel =
        std::max(tw.k1_dev / std::max(tw.k1_peak, 1e-5), tw.k1_ddev / std::max(tw.k1_dpeak, 1e-6));
    st.k1_dev = std::max(st.k1_dev, rel);
    char buf[320];
    std::snprintf(
        buf, sizeof buf,
        "K = 1 departs from the host-rate key by %.3e of the peak (boards %.3e of %.3e, compressions "
        "%.3e of %.3e, %d steps)",
        rel, tw.k1_dev, tw.k1_peak, tw.k1_ddev, tw.k1_dpeak, tw.steps);
    expect(rel <= 1e-11, buf);
    tw.k1.reset();
  }
  void drop_twin(int h) {
    end_k1(h);
    twin[h].w.reset();
  }

  // ---------------------------------------------------------------- fast clusters and groups

  void fast_build(int f, bool wrong_rate) {
    what = wrong_rate ? "fast cluster init(), another rate" : "fast cluster init() and parts";
    const std::vector<double> before = config_of(*real);
    const bool owned = real->fast[f].owned_by_host();
    const double fs = spec[f].K * kFs * (wrong_rate ? 1.5 : 1.0);
    if (owned) {
      expect(real->fast[f].init(*real->fast_arena[f], fast_cap(), fs) == Status::invalid_argument,
             "a held fast cluster's init()");
      expect(real->fast[f].add_bank(&real->soft[f]) == -1, "a held fast cluster's add_bank");
      return refused(before);
    }
    for (World* w : {real.get(), mirror.get()}) {
      w->fast_arena[f]->reset();
      expect(w->fast[f].init(*w->fast_arena[f], fast_cap(), fs) == Status::ok, "a fast cluster's init()");
    }
    fm[f] = FastM{};
    fm[f].init = true;
    fm[f].fs = fs;
    contacts_fresh[f] = true;
    ++st.accepted;
    fast_add(f, FOp{FOp::hammer});
    // The strings in order, or (renumber) now and then in a random order: the fast strings numbered
    // anew by the cluster's init(); pos[k] is fstr k's fast index.
    std::vector<int> order;
    std::vector<int> pos(static_cast<std::size_t>(real->nstr[f]));
    for (int k = 0; k < real->nstr[f]; ++k) order.push_back(k);
    if (renumber && rng.chance(0.3))
      for (std::size_t k = order.size(); k > 1; --k)
        std::swap(order[k - 1], order[static_cast<std::size_t>(rng.below(static_cast<int>(k)))]);
    for (std::size_t k = 0; k < order.size(); ++k)
      pos[static_cast<std::size_t>(order[k])] = static_cast<int>(k);
    for (int k : order) fast_add(f, FOp{FOp::string, k});
    fast_add(f, FOp{FOp::bport, 0, 0});
    const double th = bdsm::hammer_tilt_rad(real->key[f].hammer.horizontal_fraction);
    for (int i = 0; i < spec[f].unison; ++i) {
      const int pv = fm[f].ports;
      fast_add(f, FOp{FOp::sport, pos[static_cast<std::size_t>(2 * i)], 0});
      fast_add(f, FOp{FOp::sport, pos[static_cast<std::size_t>(2 * i + 1)], 0});
      FOp c{FOp::contact};
      c.t[0] = bdsm::Term{0, 1.0};
      c.t[1] = bdsm::Term{pv, -std::cos(th)};
      c.t[2] = bdsm::Term{pv + 1, -std::sin(th)};
      c.nt = 3;
      fast_add(f, c);
    }
    for (World* w : {real.get(), mirror.get()})
      for (int i = 0; i < w->fast[f].contacts(); ++i)
        w->fast[f].set_contact_compression(i, -w->key[f].hammer.catch_distance_m);
  }
  /// One configuration call on fast cluster f (the model's op), checked and mirrored.
  void fast_add(int f, const FOp& o) {
    const std::vector<double> before = config_of(*real);
    const bool owned = real->fast[f].owned_by_host();
    auto call = [&](World& w) {
      Cl& c = w.fast[f];
      const std::span<const bdsm::Term> t(o.t, static_cast<std::size_t>(o.nt));
      switch (o.k) {
        case FOp::hammer:
          return c.add_bank(&w.hammer[f]);
        case FOp::soft:
          return c.add_bank(&w.soft[f]);
        case FOp::string:
          return c.add_string(&w.fstr[f][o.a]);
        case FOp::attached:
          return c.add_string(&w.fstr[f][o.a], 0, 0, 1.0);
        case FOp::bport:
          return c.bank_port(o.a, o.b);
        case FOp::sport:
          return c.string_port(o.a, o.b);
        case FOp::contact:
          return c.add_contact(t, w.key[f].hammer.felt_law());
        case FOp::rigid:
          return c.add_rigid(t);
        case FOp::group:
          return c.add_substep_group(&w.group[o.a]);
      }
      return -1;
    };
    std::vector<Held> entries;
    if (o.k == FOp::group) entries = entries_of(o.a);
    const int r = call(*real);
    if (owned) expect(r == -1, "a held fast cluster's add_ call");
    if (r < 0) return refused(before);
    if (o.k == FOp::group) emptied(o.a, entries);
    expect(call(*mirror) == r, "the mirror's fast add_ call");
    FastM& m = fm[f];
    m.ops.push_back(o);
    int want = -1;
    switch (o.k) {
      case FOp::hammer:
      case FOp::soft:
        want = m.banks++;
        m.bank_id.push_back(o.k == FOp::soft ? 1 : 0);
        break;
      case FOp::string:
      case FOp::attached:
        want = m.strings++;
        m.str_id.push_back(o.a);
        break;
      case FOp::bport:
      case FOp::sport:
        want = m.ports++;
        break;
      case FOp::contact:
        want = m.contacts++;
        break;
      case FOp::rigid:
        want = m.junctions++;
        break;
      case FOp::group:
        want = m.groups++;
        ++epoch[o.a];  // the group's list emptied by its new cluster
        list_fresh[o.a] = true;
        break;
    }
    expect(r == want, "a fast cluster's add_ index");
    ++st.accepted;
  }
  void fast_extra(int f) {
    what = "a fast cluster's spare part";
    const int n = real->nstr[f];
    switch (rng.below(6)) {
      case 0:
        return fast_add(f, FOp{FOp::soft});
      case 1:
        return fast_add(f, FOp{FOp::string, n});
      case 2:
        return fast_add(f, FOp{FOp::attached, n});
      case 3: {
        FOp o{FOp::rigid};
        o.t[0] = bdsm::Term{0, 1.0};
        o.nt = 1;
        return fast_add(f, o);
      }
      case 4:
        return fast_add(f, FOp{FOp::group, rng.below(nsets)});
      default: {
        FOp o{FOp::contact};
        o.t[0] = bdsm::Term{0, 1.0};
        o.nt = 1;
        return fast_add(f, o);
      }
    }
  }
  /// A fast cluster's own prepare(), set_string_runs, stage_string_update, set_spring_damper and
  /// sync_boundaries(): refused while its host holds it (the sync changes nothing of the step).
  void fast_calls(int f) {
    what = "a fast cluster's own calls";
    const bool owned = real->fast[f].owned_by_host();
    const std::vector<double> before = config_of(*real);
    switch (rng.below(5)) {
      case 0: {
        const Status r = real->fast[f].prepare();
        if (owned) {
          expect(r == Status::invalid_argument, "a held fast cluster's prepare()");
          return refused(before);
        }
        expect(mirror->fast[f].prepare() == r, "the mirror's fast prepare()");
        return;
      }
      case 1: {
        const bool on = rng.chance(0.5);
        const Status r = real->fast[f].set_string_runs(on);
        if (owned) {
          expect(r == Status::invalid_argument, "a held fast cluster's set_string_runs");
          return refused(before);
        }
        expect(r == Status::ok && mirror->fast[f].set_string_runs(on) == r,
               "a free fast cluster's set_string_runs");
        return;
      }
      case 2: {
        const Status r = real->fast[f].stage_string_update(0);
        expect(documented(r, {Status::ok, Status::not_ready, Status::invalid_argument}),
               "stage_string_update's status");
        if (owned) expect(r == Status::invalid_argument, "a held fast cluster's stage_string_update");
        if (r != Status::ok) return refused(before);
        expect(mirror->fast[f].stage_string_update(0) == r, "the mirror's fast stage_string_update");
        return;
      }
      case 3: {
        const Status r = real->fast[f].set_spring_damper(0, 1e3, 1.0);
        if (owned) expect(r == Status::invalid_argument, "a held fast cluster's set_spring_damper");
        if (r != Status::ok) return refused(before);
        expect(mirror->fast[f].set_spring_damper(0, 1e3, 1.0) == r, "the mirror's set_spring_damper");
        return;
      }
      default:
        real->fast[f].sync_boundaries();
        mirror->fast[f].sync_boundaries();
        return;
    }
  }
  void group_init(int g) {
    const int variant = rng.below(10);
    static const char* names[] = {"group init()",
                                  "group init(), null fast cluster",
                                  "group init(), another set's fast cluster",
                                  "group init(), a host as fast cluster",
                                  "group init(), another K",
                                  "group init(), too few modes",
                                  "group init(), an invalid K"};
    const int v = variant < 4 ? 0 : variant - 3;
    what = names[v];
    GroupM n;
    n.fast = g;
    n.K = spec[g].K;
    n.total = real->total[g];
    n.dash = spec[g].damped ? n.total : 0;
    switch (v) {
      case 1:
        n.fast = kNone;
        break;
      case 2: {
        n.fast = nsets > 1 ? (g + 1 + rng.below(nsets - 1)) % nsets : g;
        n.K = spec[n.fast].K;
        n.total = real->total[n.fast] + rng.below(2) * real->total[g];
        n.dash = spec[n.fast].damped || rng.chance(0.5) ? n.total : 0;
        break;
      }
      case 3:
        n.fast = -2 - rng.below(hosts), n.K = 1;
        break;
      case 4:
        n.K = spec[g].K == 2 ? 4 : 2;
        break;
      case 5:
        if (spec[g].damped && rng.chance(0.5))
          n.dash = 0;
        else
          n.total = n.dash = std::max(1, n.total / 2);
        break;
      case 6:
        n.K = rng.chance(0.5) ? 0 : Group::kMaxSubsteps + 1;
        break;
      default:
        break;
    }
    const std::vector<double> before = config_of(*real);
    const bool held = real->group[g].holder() != nullptr;
    auto call = [&](World& w) {
      Cl* fast = n.fast >= 0 ? &w.fast[n.fast] : n.fast <= -2 ? &w.host[-2 - n.fast] : nullptr;
      if (!held) w.group_arena[g]->reset();
      return w.group[g].init(*w.group_arena[g], fast, n.K, n.total, n.dash);
    };
    const Status r = call(*real);
    expect(documented(r, {Status::ok, Status::invalid_argument, Status::out_of_memory}),
           "a group init()'s status");
    if (held) {
      expect(r == Status::invalid_argument, "a held group's init()");
      return refused(before);
    }
    forgotten(g);
    const bool valid = n.fast != kNone && n.K >= 1 && n.K <= Group::kMaxSubsteps;
    expect((r == Status::ok) == valid, "a group init()'s result");
    expect(call(*mirror) == r, "the mirror's group init()");
    n.init = r == Status::ok;
    gm[g] = n;
    ++epoch[g];
    list_fresh[g] = true;
    group_stepped[g] = false;
    ++st.accepted;
  }

  // ---------------------------------------------------------------- states and updates

  /// The twin of the host whose sets include f (its fast side is there), or -1.
  [[nodiscard]] int twin_of_set(int f) const {
    for (int h = 0; h < kHosts; ++h)
      if (twin[h].w && (twin[h].sets & (1u << f)) != 0) return h;
    return -1;
  }
  void fast_state(int f) {
    what = "a fast bank's state set directly";
    const int t = twin_of_set(f);
    const bool hammer = rng.chance(0.3);
    const int k = rng.below(real->nstr[f] + 1);
    const bool clear = rng.chance(0.3);
    const int n = rng.below(std::max(1, real->fstr[f][k].bank().modes()));
    const double q = rng.uniform(-1e-7, 1e-7), v = rng.uniform(-1e-3, 1e-3);
    auto act = [&](World& w) {
      if (hammer)
        w.hammer[f].set_state(0, w.hammer[f].position(0), v * 100.0);
      else if (clear)
        w.fstr[f][k].bank().clear();
      else
        w.fstr[f][k].bank().set_state(n, q, v);
    };
    act(*real);
    act(*mirror);
    if (t >= 0) {
      act(*twin[t].w);
      if (twin[t].k1) {
        if (hammer)
          twin[t].k1->hammer[f].set_state(0, twin[t].k1->hammer[f].position(0), v * 100.0);
        else
          end_k1(t);  // a fast string's state is relative to its held flow: no host-rate equal
      }
    }
    if (hammer)
      canon_hammer[f] = true;
    else
      canon_fstr[f][k] = true;
  }
  void strike(int f) {
    what = "a strike";
    if (real->fast[f].contacts() == 0) return;
    const double speed = rng.uniform(0.5, 4.0);
    const int t = twin_of_set(f);
    const double gap = 2.0 * speed / kFs;
    double dmax = -1e300;
    for (int i = 0; i < real->fast[f].contacts(); ++i)
      dmax = std::max(dmax, real->fast[f].contact_state(i).compression);
    std::vector<double> d;
    for (int i = 0; i < real->fast[f].contacts(); ++i)
      d.push_back(real->fast[f].contact_state(i).compression - dmax - gap);
    for (World* w : {real.get(), mirror.get()}) {
      for (int i = 0; i < w->fast[f].contacts(); ++i)
        w->fast[f].set_contact_compression(i, d[static_cast<std::size_t>(i)]);
      w->hammer[f].set_state(0, w->hammer[f].position(0), speed);
    }
    if (t >= 0) {
      World& w = *twin[t].w;
      for (int i = 0; i < w.fast[f].contacts(); ++i)
        w.fast[f].set_contact_compression(i, d[static_cast<std::size_t>(i)]);
      w.hammer[f].set_state(0, w.hammer[f].position(0), speed);
      if (twin[t].k1) {
        World& k = *twin[t].k1;
        for (int i = 0; i < real->fast[f].contacts(); ++i)
          k.host[t].set_contact_compression(twin[t].k1_contact0[f] + i, d[static_cast<std::size_t>(i)]);
        k.hammer[f].set_state(0, k.hammer[f].position(0), speed);
      }
    }
    canon_hammer[f] = true;
    contacts_fresh[f] = true;  // every contact set again: no warm start from earlier steps
  }
  /// Every bank of set f cleared (a key silenced and reset).
  void clear_set(int f) {
    what = "a set's banks cleared";
    const int t = twin_of_set(f);
    if (t >= 0) end_k1(t);
    for (World* w : {real.get(), mirror.get(), t >= 0 ? twin[t].w.get() : nullptr}) {
      if (w == nullptr) continue;
      w->hammer[f].clear();
      w->soft[f].clear();
      for (int k = 0; k <= w->nstr[f]; ++k) w->fstr[f][k].bank().clear();
    }
    canon_hammer[f] = canon_soft[f] = true;
    for (bool& b : canon_fstr[f]) b = true;
  }
  /// Host h's boards at random states and its string at rest, then its sync_boundaries() (a host
  /// that holds no group: nothing carried).
  void clear_host(int h) {
    what = "a host's boards and string set directly";
    const double q[2] = {rng.uniform(-1e-6, 1e-6), rng.uniform(-1e-6, 1e-6)};
    const double v[2] = {rng.uniform(-1e-3, 1e-3), rng.uniform(-1e-3, 1e-3)};
    carried(h);
    for (World* w : {real.get(), mirror.get(), twin[h].w.get(), twin[h].k1.get()}) {
      if (w == nullptr) continue;
      for (int j = 0; j < 2; ++j) w->board[h][j].set_state(0, q[j], v[j]);
      w->hstr[h].bank().clear();
      w->host[h].sync_boundaries();
    }
    canon_board[h][0] = canon_board[h][1] = canon_hstr[h] = true;
  }
  /// A group that stepped goes to a host initialized again: its holder's init() releases it (as a
  /// key initialized again does), the new host attaches its strings in a random order (each attach
  /// takes its string's held state: attached_entry), the set's banks are cleared or set and its
  /// hammer thrown, and the new host prepares (a twin given those held states checks the rest).
  void retake(int g) {
    for (int a = 0; a < hosts; ++a)
      if (real->group[g].holder() == &real->host[a]) rebuild_host(a);
    const int b = rng.below(hosts);
    rebuild_host(b);
    clear_host(b);
    add_group(b, g);
    attach_all(b, static_cast<int>(hm[b].groups.size()) - 1);
    if (gm[g].fast < 0) return;
    clear_set(gm[g].fast);
    if (rng.chance(0.5)) fast_state(gm[g].fast);
    strike(gm[g].fast);
    prepare(b);
  }
  void rebuild_host(int h) {
    host_init(h, false);
    host_add_bank(h, 0);
    host_add_bank(h, 1);
    if (rng.chance(0.4)) host_add_string(h);
  }
  void board_state(int h) {
    what = "a board's state set directly, then sync_boundaries";
    const int j = rng.below(2);
    const double q = rng.uniform(-1e-6, 1e-6), v = rng.uniform(-1e-3, 1e-3);
    carried(h);
    for (World* w : {real.get(), mirror.get(), twin[h].w.get(), twin[h].k1.get()}) {
      if (w == nullptr) continue;
      w->board[h][j].set_state(0, q, v);
      w->host[h].sync_boundaries();
    }
    canon_board[h][j] = true;
  }
  void stage(int h, bool now) {
    what = now ? "update_string_impedances" : "stage_string_update";
    const int s = rng.below(std::max(1, hm[h].strings));
    double c = 0.0;
    const int set = s < hm[h].strings ? hm[h].slot_set[static_cast<std::size_t>(s)] : kNone;
    if (set != kNone && gm[set].fast >= 0) c = rng.uniform(0.0, 2.0) * real->c_full[gm[set].fast][0];
    const std::vector<double> before = config_of(*real);
    std::vector<World*> ws = {real.get(), mirror.get(), twin[h].w.get(), twin[h].k1.get()};
    for (World* w : ws)
      if (w != nullptr && s < kSlots) w->hook[h].c[s] = c;
    const int one[1] = {s};
    auto call = [&](World& w) {
      return now ? w.host[h].update_string_impedances(std::span<const int>(one, 1))
                 : w.host[h].stage_string_update(s);
    };
    const Status r = call(*real);
    expect(documented(r, {Status::ok, Status::not_ready, Status::invalid_argument, Status::unstable}),
           "an update's status");
    if (r != Status::ok && !(now && r == Status::unstable)) return refused(before);
    for (std::size_t i = 1; i < ws.size(); ++i)
      if (ws[i] != nullptr) expect(call(*ws[i]) == r, "an update on the mirror, twin or host-rate key");
    ++st.accepted;
  }
  void contact(int f) {
    what = "set_contact_compression";
    if (real->fast[f].contacts() == 0) return;
    const int c = rng.below(real->fast[f].contacts());
    const double d = rng.uniform(-2e-3, 1e-6);
    const int t = twin_of_set(f);
    real->fast[f].set_contact_compression(c, d);
    mirror->fast[f].set_contact_compression(c, d);
    if (t >= 0) {
      twin[t].w->fast[f].set_contact_compression(c, d);
      if (twin[t].k1) twin[t].k1->host[t].set_contact_compression(twin[t].k1_contact0[f] + c, d);
    }
  }
  void energies() {
    what = "energy()";
    for (int h = 0; h < kHosts; ++h) {
      const double e = real->host[h].energy();
      if (real->host[h].prepared()) expect(std::isfinite(e), "a prepared host's energy");
    }
  }

  // ---------------------------------------------------------------- steps

  /// Host h's part of a world, for the twin: its boards and string, its sets' banks, records,
  /// contacts and dashpots, its audit.
  std::vector<double> part_of(World& w, int h, std::vector<std::string>* label = nullptr, bool audit = true) {
    std::vector<double> v;
    auto mark = [&](const std::string& s) {
      if (label != nullptr) label->resize(v.size(), s);
    };
    put_bank(v, w.board[h][0]);
    put_bank(v, w.board[h][1]);
    mark("boards");
    put_bank(v, w.hstr[h].bank());
    mark("host-rate string");
    for (int g : hm[h].groups) {
      const int f = gm[g].fast;
      if (f < 0) continue;
      put_bank(v, w.hammer[f]);
      put_bank(v, w.soft[f]);
      mark("set " + std::to_string(f) + " hammer, soft");
      for (int k = 0; k <= w.nstr[f]; ++k) {
        put_bank(v, w.fstr[f][k].bank());
        v.push_back(w.fstr[f][k].dashpot());
        mark("set " + std::to_string(f) + " string " + std::to_string(k));
      }
      for (int c = 0; c < w.fast[f].contacts(); ++c) v.push_back(w.fast[f].contact_state(c).compression);
      mark("set " + std::to_string(f) + " compressions");
      put_records(v, w.group[g]);
      mark("group " + std::to_string(g) + " records");
    }
    if (!audit) return v;
    const std::vector<double> a = audit_of(w.host[h].last_audit());
    v.insert(v.end(), a.begin(), a.end());
    v.push_back(double(w.host[h].prepared()));
    return v;
  }
  void steps(int count) {
    what = "steps";
    for (int i = 0; i < count && fail.empty(); ++i) {
      bool live[kHosts] = {};
      double e0[kHosts] = {};
      for (int h = 0; h < kHosts; ++h) {
        live[h] = real->host[h].prepared();
        if (!live[h]) continue;
        if (rng.chance(0.05) && hm[h].strings > 0) effort(h);
        e0[h] = real->host[h].energy();
      }
      step_world();
      for (Cl& c : mirror->host) c.step<true>();
      for (int h = 0; h < kHosts; ++h) {
        if (twin[h].w) twin[h].w->host[h].step<true>();
        if (twin[h].k1) twin[h].k1->host[h].step<true>();
      }
      ++st.steps;
      for (int h = 0; h < kHosts; ++h) {
        if (!live[h]) continue;
        const double e1 = real->host[h].energy();
        const bdsm::ClusterAudit& au = real->host[h].last_audit();
        const double err = (e1 - e0[h]) - (au.ext_work - au.dissipated + au.parametric_work);
        const double den = std::max(
            {e0[h], e1, std::fabs(au.ext_work) + au.dissipated, au.gross_work, prev_gross[h], 1e-30});
        prev_gross[h] = au.gross_work;
        st.t3 = std::max(st.t3, std::fabs(err) / den);
        if (!(std::fabs(err) / den < 1e-11) && fail.empty()) {
          char buf[320];
          std::snprintf(
              buf, sizeof buf,
              "T3 of host %d: balance %.3e (E %.6e -> %.6e, ext %.3e, dissipated %.3e, parametric %.3e, "
              "gross %.3e)",
              h, std::fabs(err) / den, e0[h], e1, au.ext_work, au.dissipated, au.parametric_work,
              au.gross_work);
          expect(false, buf);
          if (trace) describe(h);
        }
        stepped(h);
      }
      expect(same(state_of(*real), state_of(*mirror)), "the mirror departs (a refused call changed a state)");
      for (int h = 0; h < kHosts; ++h) {
        Twin& tw = twin[h];
        if (!tw.w) continue;
        ++st.twin_steps;
        const std::vector<double> pr = part_of(*real, h), pt = part_of(*tw.w, h);
        if (!same(pr, pt) && fail.empty()) {
          std::vector<std::string> lab;
          (void)part_of(*real, h, &lab);
          std::size_t at = 0;
          while (at < pr.size() && at < pt.size() && std::memcmp(&pr[at], &pt[at], sizeof(double)) == 0) ++at;
          expect(false, "host " + std::to_string(h) + " departs from its fresh twin after " +
                            std::to_string(tw.steps) + " steps, " + first_difference(pr, pt) + " (" +
                            (at < lab.size() ? lab[at] : "audit") + ")");
        }
        ++tw.steps;
        if (tw.k1) {
          ++st.k1_steps;
          for (int j = 0; j < 2; ++j) {
            const double a = real->board[h][j].flow_end(0), b = tw.k1->board[h][j].flow_end(0);
            tw.k1_peak = std::max(tw.k1_peak, std::fabs(b));
            tw.k1_dev = std::max(tw.k1_dev, std::fabs(a - b));
          }
          for (int g : hm[h].groups) {  // the compressions, against their own peak
            const int f = gm[g].fast;
            for (int c = 0; c < real->fast[f].contacts(); ++c) {
              const double a = real->fast[f].contact_state(c).compression;
              const double b = tw.k1->host[h].contact_state(tw.k1_contact0[f] + c).compression;
              tw.k1_dpeak = std::max(tw.k1_dpeak, std::fabs(b));
              tw.k1_ddev = std::max(tw.k1_ddev, std::fabs(a - b));
            }
          }
        }
        if (!real->host[h].prepared()) drop_twin(h);
      }
    }
  }
  /// The world's hosts, one sample each: serially, or as jobs of one block of the pool (the file comment). A
  /// host that another host holds as a group's fast cluster is stepped by it alone: step() does nothing
  /// there.
  void step_world() {
    if (pool != nullptr) expect(pool->begin_block(++block, participants) == Status::ok, "begin_block()");
    for (Cl& c : real->host) {
      if (pool == nullptr || !c.initialized() || c.owned_by_host() || !(c.executor_bound() || bind(c))) {
        c.step<true>();
        continue;
      }
      expect(c.run_job<true>(1, 1 + job_rng.below(participants)) == Status::ok, "a job was refused");
      expect(c.last_job_fault() == Status::ok && c.staged_inputs() == 0, "a job faulted or left inputs");
      ++st.jobs;
    }
    if (pool == nullptr) return;
    pool->end_block();
    watchdog->tick();
  }
  /// Binds a prepared host to the pool; false where it is not prepared yet (step() does nothing there).
  bool bind(Cl& c) {
    if (!c.prepared()) return false;
    const Status r = c.bind_executor<JobWait>(*pool);
    if (expect(r == Status::ok, "bind_executor()")) ++st.binds;
    return r == Status::ok;
  }
  /// A known effort for host h's next step on one of its strings and, on a key's, now and then on its hammer:
  /// per-step calls, and for a bound host of the threaded world its input log.
  void effort(int h) {
    const int s = rng.below(hm[h].strings);
    const int set = hm[h].slot_set[static_cast<std::size_t>(s)];
    const int port = set == kNone ? 0 : rng.below(3);
    const double e = rng.uniform(-0.05, 0.05);
    Cl& c = real->host[h];
    const bool log = c.executor_bound();
    if (log) {
      expect(c.stage_string_effort(0, s, port, e) == Status::ok, "staging an effort");
      ++st.staged;
    }
    for (World* w : {log ? nullptr : real.get(), mirror.get(), twin[h].w.get(), twin[h].k1.get()})
      if (w != nullptr) w->host[h].external_string_effort(s, port, e);
    if (set == kNone || gm[set].fast < 0 || !rng.chance(0.5)) return;
    const int f = gm[set].fast;
    if (log) {
      const auto g = std::find(hm[h].groups.begin(), hm[h].groups.end(), set) - hm[h].groups.begin();
      expect(c.stage_fast_bank_effort(static_cast<int>(g), 0, 0, 0, -e) == Status::ok,
             "staging an effort on a fast cluster");
      ++st.staged;
    }
    for (World* w : {log ? nullptr : real.get(), mirror.get(), twin[h].w.get()})
      if (w != nullptr) w->fast[f].external_bank_effort(0, 0, -e);
    if (twin[h].k1) twin[h].k1->host[h].external_bank_effort(twin[h].k1_hammer[f], 0, -e);
  }
  /// Host h stepped prepared: its part's states came from steps (no twin starts there).
  void stepped(int h) {
    canon_board[h][0] = canon_board[h][1] = false;
    if (hm[h].hstr) canon_hstr[h] = false;
    for (int g : hm[h].groups) {
      list_fresh[g] = false;
      group_stepped[g] = true;
      const int f = gm[g].fast;
      if (f < 0) continue;
      contacts_fresh[f] = false;
      canon_hammer[f] = canon_soft[f] = false;
      for (bool& b : canon_fstr[f]) b = false;
    }
  }

  // ---------------------------------------------------------------- the sequence

  void build() {
    for (int f = 0; f < nsets; ++f) {
      fast_build(f, false);
      op = 0;
      what = "group init()";
      GroupM n;
      n.fast = f;
      n.K = spec[f].K;
      n.total = real->total[f];
      n.dash = spec[f].damped ? n.total : 0;
      for (World* w : {real.get(), mirror.get()})
        expect(w->group[f].init(*w->group_arena[f], &w->fast[f], n.K, n.total, n.dash) == Status::ok,
               "group init()");
      n.init = true;
      gm[f] = n;
      ++epoch[f];
    }
    for (int h = 0; h < hosts; ++h) {
      host_init(h, false);
      host_add_bank(h, 0);
      host_add_bank(h, 1);
      if (rng.chance(0.5)) host_add_string(h);
    }
  }
  int last_h = 0, last_f = 0;
  void call() {
    const int h = last_h = rng.below(hosts);
    const int f = last_f = rng.below(nsets);
    const int r = rng.below(100);
    if (r < 6) {
      if (rng.chance(0.15))
        host_init(h, true);
      else
        rebuild_host(h);
    } else if (r < 9) {
      if (hm[h].banks < 2) host_add_bank(h, hm[h].banks);  // each board once
    } else if (r < 11) {
      if (!hm[h].hstr) host_add_string(h);
    } else if (r < 22) {
      add_group(h, f);
      if (rng.chance(0.7)) attach_all(h, static_cast<int>(hm[h].groups.size()) - 1);
    } else if (r < 30) {
      attach_all(h, rng.below(static_cast<int>(hm[h].groups.size()) + 1) - (rng.chance(0.1) ? 1 : 0));
    } else if (r < 34) {
      attach(h, rng.below(static_cast<int>(hm[h].groups.size()) + 1), rng.below(kStrMax + 1) - 1);
    } else if (r < 36) {
      runs(h);
    } else if (r < 50) {
      prepare(h);
    } else if (r < 53) {
      sync(h);
    } else if (r < 59) {
      group_init(f);
    } else if (r < 63) {
      fast_build(f, rng.chance(0.15));
    } else if (r < 66) {
      fast_extra(f);
    } else if (r < 70) {
      fast_calls(f);
    } else if (r < 74) {
      fast_state(f);
    } else if (r < 78) {
      strike(f);
    } else if (r < 80) {
      contact(f);
    } else if (r < 82) {
      board_state(h);
    } else if (r < 86) {
      stage(h, rng.chance(0.3));
    } else if (r < 87) {
      energies();
    } else if (r < 89) {
      clear_set(f);
    } else if (r < 92) {
      if (group_stepped[f]) retake(f);
    } else {
      steps(1 + rng.below(rng.chance(0.2) ? 120 : 24));
    }
  }
  void run(int calls) {
    build();
    for (op = 1; op <= calls && fail.empty(); ++op) {
      call();
      ++st.ops;
      if (trace) std::printf("%d %s (host %d, set %d)\n", op, what, last_h, last_f);
      if (fail.empty()) expect(same(state_of(*real), state_of(*mirror)), "the mirror departs");
    }
    if (fail.empty()) {
      what = "the end";
      steps(60);
      for (int h = 0; h < kHosts; ++h) drop_twin(h);
    }
    ++st.sequences;
  }
};

/// Run the sequences of the given seeds (renumber: fast clusters numbered anew now and then; max_p above 1:
/// the threaded case, a pool of 2 to max_p participants in turn), print the totals and return the failures
/// (each failure's seed reruns it alone: BDSM_SUBSTEP_FUZZ_SEED with BDSM_SUBSTEP_FUZZ_SEQUENCES=1, with
/// BDSM_SUBSTEP_FUZZ_RENUMBER=1 for the renumbered case's, and BDSM_P3_MAX_P as the failure of a threaded one
/// gives it).
std::vector<std::string> run_seeds(const std::vector<std::uint64_t>& seeds, Stats& st, bool renumber = false,
                                   int max_p = 1) {
  std::vector<std::string> fails;
  for (std::uint64_t seed : seeds) {
    Fuzz z(seed, st, renumber, max_p);
    z.run(90);
    if (!z.fail.empty()) fails.push_back(z.fail);
  }
  std::printf(
      "substep config fuzz: %ld sequences, %ld calls (%ld accepted, %ld refused), %ld steps; "
      "prepare() %ld ok, %ld refused (%ld lists not the host's own), %ld clean; %ld attaches checked "
      "(%ld carrying a held state; %ld refused as the list holds the string, %ld for want of room; %ld "
      "held states forgotten for room); %ld twins (%ld of lists attached again after steps) over %ld host "
      "steps, %ld host-rate keys over %ld (worst %.2e); T3 worst %.2e; %zu failing\n",
      st.sequences, st.ops, st.accepted, st.refused, st.steps, st.prepare_ok, st.prepare_refused, st.foreign,
      st.clean, st.attaches, st.carried, st.again, st.full, st.forgot, st.twins, st.retaken, st.twin_steps,
      st.k1, st.k1_steps, st.k1_dev, st.t3, fails.size());
  if (max_p > 1)
    std::printf(
        "  in jobs at P = 2 to %d: %ld jobs, %ld bindings, %ld plans built again on a bound host, %ld "
        "prepare() calls with a worker still in the last job, %ld efforts staged; the workers entered %ld "
        "jobs and ran %ld units, %ld claims held (%ld units after one)\n",
        max_p, st.jobs, st.binds, st.rebuilt, st.met_worker, st.staged, st.worker_jobs, st.worker_units,
        st.straggles, st.straggler_units);
  for (std::size_t i = 0; i < fails.size() && i < 8; ++i) {
    INFO(fails[i]);
    CHECK(false);
  }
  return fails;
}

}  // namespace

TEST_CASE("Sub-stepping configuration fuzz: shared groups, refusals and fresh twins",
          "[substep][fuzz][config]") {
  const int count = env_int("BDSM_SUBSTEP_FUZZ_SEQUENCES", 150);
  const auto first = static_cast<std::uint64_t>(env_int("BDSM_SUBSTEP_FUZZ_SEED", 1));
  std::vector<std::uint64_t> seeds;
  for (int i = 0; i < count; ++i) seeds.push_back(first + static_cast<std::uint64_t>(i));
  Stats st;
  CHECK(run_seeds(seeds, st, env_int("BDSM_SUBSTEP_FUZZ_RENUMBER", 0) != 0).empty());
  CHECK(st.twin_steps > 0);
  CHECK(st.prepare_ok > 0);
  CHECK(st.prepare_refused > 0);
}

// As above, with each fast cluster's strings added in a random order at three of ten of its builds
// (its init() numbers them anew; the verification of 74ae2c4 added it to its fuzz): a list attached
// before such a build names other strings by the same indices (prepare() refuses it), and an attach
// after it may name a string the list holds already under its old index (refused).
TEST_CASE("Sub-stepping configuration fuzz: fast clusters numbered anew", "[substep][fuzz][config]") {
  const int count = env_int("BDSM_SUBSTEP_FUZZ_SEQUENCES", 100);
  const auto first = static_cast<std::uint64_t>(env_int("BDSM_SUBSTEP_FUZZ_SEED", 1000001));
  std::vector<std::uint64_t> seeds;
  for (int i = 0; i < count; ++i) seeds.push_back(first + static_cast<std::uint64_t>(i));
  Stats st;
  CHECK(run_seeds(seeds, st, true).empty());
  CHECK(st.twin_steps > 0);
  CHECK(st.prepare_ok > 0);
}

// Sequences the fuzz found failing, run in every ctest:
//   - the verification of da70bfd's million sequences (seeds 2000001 to 3000000, dev) and its 320000
//     under asan (3000001 to 3320000): 2063329, 2210993, 2244995, 2371159, 2541753, 2598785, 2751436,
//     2797815, 2815854, 2840932 and 3118476 each had prepare() take a list another host had built with
//     the same numbering (the twin of the taking host started elsewhere, in the stale carry's rounding).
//     The ownership model now refuses that outright (own_lists).
//   - the same million: 2061582, 2703577, 2775910 and 2947766 had K = 1 depart from the host-rate key
//     by 1.0e-11 to 3.8e-11 of a board floor of 1 um/s, at a contact's onset (end_k1 has the why).
//   - the verification of 74ae2c4, with the held-state model checking every sequence (it skipped a
//     group once a list had held a string twice or the group had had more than kMaxStrings strings):
//     71271166 and 71064138 attached a string its list held under another index (its fast cluster
//     holding it twice), which took a fresh entry beside the string's own; 71000116, 71000119 and
//     71000634 attached a string new to the group when every entry past the list's end was a string's
//     the fast cluster held, and took one, losing that string's held state; with the fast clusters
//     numbered anew (the case above), 73054073 and 73070571 attached a string its list held under its
//     old index. Each such attach is refused now; on 74ae2c4's core each sequence fails at it.
TEST_CASE("Sub-stepping configuration fuzz: the regression seeds", "[substep][fuzz][config]") {
  const std::vector<std::uint64_t> seeds = {2063329, 2210993,  2244995,  2371159,  2541753,  2598785, 2751436,
                                            2797815, 2815854,  2840932,  3118476,  2061582,  2703577, 2775910,
                                            2947766, 71271166, 71064138, 71000116, 71000119, 71000634};
  Stats st;
  CHECK(run_seeds(seeds, st).empty());
  CHECK(run_seeds({73054073, 73070571}, st, true).empty());
  CHECK(st.foreign > 0);
  CHECK(st.again > 0);
  CHECK(st.full > 0);
}

// Claim: the hosts stepped in jobs on a test pool's threads keep every property above: the mirror's and the
// fresh twins' bits at every step, T3's balance, the documented statuses of every configuration call made on
// a bound cluster, the same as the mirror's; its prepare(), taken or refused, returns with the pool quiesced
// (a third of the workers' claims held until then or until the next job, so that some of the calls meet a
// worker still inside: counted) and builds the plan again; no race (ThreadSanitizer, in the tsan label), no
// hang (the watchdog), and no unit run by a worker held at a claim of an earlier job. Method: the sequences
// of the first case from seeds of their own, a pool of 2 to max_spin_p participants by the seed. Exact bits.
TEST_CASE("Sub-stepping configuration fuzz: the hosts stepped in jobs on threads",
          "[substep][fuzz][config][job][tsan]") {
  const int max_p = bdsmtest::pool::max_spin_p();
  if (max_p < 2) SKIP("one core: no worker to run beside the caller");
  const int count = env_int("BDSM_SUBSTEP_FUZZ_SEQUENCES", 100);
  const auto first = static_cast<std::uint64_t>(env_int("BDSM_SUBSTEP_FUZZ_SEED", 3000001));
  std::vector<std::uint64_t> seeds;
  for (int i = 0; i < count; ++i) seeds.push_back(first + static_cast<std::uint64_t>(i));
  Stats st;
  CHECK(run_seeds(seeds, st, false, max_p).empty());
  CHECK(st.straggler_units == 0);
  if (count < 100) return;
  CHECK(st.jobs > 0);
  CHECK(st.rebuilt > 0);
  CHECK(st.met_worker > 0);
  CHECK(st.staged > 0);
  CHECK(st.straggles > 0);
  CHECK(st.worker_units > 0);
}
