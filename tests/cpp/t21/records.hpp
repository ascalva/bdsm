#pragma once
// T21's records: Leg A's frame (ADR-0003 7.3 and 7.4; the P3 plan, P3.1; read-tests.md 3.3). What
// a run records, how it is filled without allocating, and how two runs' records compare.
//
// Per sample, after the step and its tail (the observer's end_sample):
//   - every cluster, a group's fast cluster included, through ClusterTestAccess: R0H, rhs_h, delta0,
//     Delta, ge and Z_H per host row; phi, f_start, f_end and e_S per solver port; lambda, frel and
//     x per junction; F, d, F_prev and F_prev2 per contact with every ContactState field; the
//     board's row efforts (bank_eff_) and the strings' (str_eff_), the external rows; each string
//     slot's reaction, start velocity and dashpot port; the host blocks' update counts and pivots;
//     the update service's pending lists; the clock, the tick and every counter; the last host
//     update; A6's per-group records (runs, host solves, the held flows, the slow records, the
//     relation, the runs' contact records, the strings' snapshots q0 and v0) through the groups'
//     public accessors;
//   - every bank (each once: a cluster's, Parts', an assembly's): its modes (q and v, in T's own
//     bits: a float that holds a subnormal is not read through a conversion flush-to-zero
//     flushes), port flows, external efforts and elements. Every bank's modes: a string's, a board
//     no output reads, a hammer's. Level 0 asks for every state bit for bit, and a mode a stepper
//     got wrong may show in no other quantity, or only samples later;
//   - every string: its boundary record, interior flows, dashpot record, and its bank as above;
//   - the assemblies' private states behind their outputs (ClusterTestAccess): the catch flags, the
//     balance's carried gross work, the mics' radiation carry, a StringKey's dashpot targets;
//   - the FDN tails' outputs, the dampers' tables, the scene's outputs and telemetry, and the
//     assemblies' outputs in double before their cast to float (Parts::observed: process()'s
//     observer, P3.3 on);
//   - last, under each object's own name, what the accessors compute from the states on access:
//     every bank's port displacements, a bridge's volume velocity, an FDN tail's stored energy,
//     and on an audited sample every cluster's, assembly's, bank's and string's energy. So the
//     first difference of a sample is a state or a stored record where one differs, not an energy
//     or a displacement computed from it.
// On audited samples also every audit (the clusters', the banks', the FDN's), the scene's audit
// outputs, and T3's energies before the sample: every top-level cluster's and assembly's energy()
// at the observer's begin_sample (after the sample's events).
// Two states are in no record, since no accessor shows them: the FDN's delay lines and section stores, which
// show in its outputs and its energy; and the memory of the bridge's high-pass (HighBandDrive), which shows
// in the energy it passes on. A bit there that the next sum rounds away is not seen.
// At the end every state again, hashed per quantity: a plain sample's walk. The last sample's record
// holds the same states, so the hashes add what a stepper changes after its last sample's records
// (in its end_block, say).
// Every mode every sample costs little (2026-12-19, -O2, interleaved): the library's runs at the
// TSan cut and the quick length take x1.07 the time of records with only the hammers' and the
// boards' behind outputs (x0.94-1.25 per run) at 1.0-2.7 times the words (the 88-hammer proxy's
// record 71,338 words, its lockstep buffer 18.3 MB). A mode's word costs about 0.35 ns to fill; a
// hash word (mix64, as HashSink) would cost about 5.8 ns.
//
// How: a RecordPlan lists the scene's objects once (every cluster and the groups' fast clusters,
// each cluster's banks and strings, then Parts' own and the assemblies' members not reached yet,
// the assemblies, the bridges, tails and dampers, the outputs), each named by the first path that
// reaches it ("bridge_key0.cluster.bank1"). One walker, a template on its sink, visits the plan's
// quantities in a fixed order. LayoutSink names the quantities and counts their words (once per
// recorder; it allocates); FillSink writes their bits into a record and HashSink hashes each, and
// neither allocates. Both check every quantity's word kind and count against the layout, so a
// scene whose shape changed mid-run fails loudly instead of comparing shifted words.
//
// Parts. In a job whose outputs trail the cluster (BridgeKey's trailing output unit: outputs_deferred()),
// a sample's records cannot all be read at one time: when the sample has stepped, its outputs are not
// made yet and the unit's state is another participant's; when its outputs are shown, after the job,
// the cluster has stepped the job's other samples. So every quantity belongs to a part (Part): the
// state, read as each sample ends; the shown outputs, read per sample after the job; and the state that
// trails (the FDN's outputs, audit and energy, the last energy through the bridge's high-pass, the mics'
// carry, the balance's running values), read at the job's last sample, when it is that sample's. A walk
// can fill, and a comparison compare, some parts alone; an excluded trailing part is never evaluated (it
// may be being written). Where the outputs do not trail, every part is read at the sample's end.
//
// A record is a span of 64-bit words: a double's bits, a float's bits (the low 32) or an integer.
// compare_slot() compares two records on bit patterns, never with ==: equal bits pass; two NaNs of
// different bits are listed apart, not failed (P5a's rule); anything else fails, and the first
// difference keeps its sample, quantity, index and both words, which driver.hpp names in full.

#include <algorithm>
#include <bit>
#include <cinttypes>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include "bdsm/junctions/substep.hpp"

#include "t21/scene.hpp"

namespace bdsm {

/// The seam Cluster, TwoAxisBridge, KeyChord, BridgeKey and StringKey befriend (cluster.hpp declares
/// it; the P3 plan, P3.1): read access to a cluster's per-sample vectors and slots and to the
/// states behind an assembly's outputs, each over the counts in use, and the few writes the
/// records' self-test injects through (test_t21_reference.cpp). One definition for the five
/// classes, in tests only.
struct ClusterTestAccess {
  // ---- a cluster's counts and members
  template <class T>
  static int host_ports(const Cluster<T>& c) noexcept {
    return c.n_hport_;
  }
  template <class T>
  static int solver_ports(const Cluster<T>& c) noexcept {
    return c.n_ports_;
  }
  template <class T>
  static int junctions(const Cluster<T>& c) noexcept {
    return c.n_junctions_;
  }
  template <class T>
  static int banks(const Cluster<T>& c) noexcept {
    return c.n_banks_;
  }
  template <class T>
  static int strings(const Cluster<T>& c) noexcept {
    return c.n_strings_;
  }
  template <class T>
  static int hosts(const Cluster<T>& c) noexcept {
    return c.n_hosts_;
  }
  /// The group_run phases a cluster's last job sample opened (cluster_job.hpp: the passes that ran two
  /// sub-stepped groups or more as units).
  template <class T>
  static int job_run_phases(const Cluster<T>& c) noexcept {
    return c.job_run_phases_;
  }
  /// The sub-stepped groups whose begin had something to do at c's last step (cluster_quiet.hpp: not a quiet
  /// key's whose last commit has formed it). A job opens a phase for the begins where there are two or more.
  template <class T>
  static int group_begins(const Cluster<T>& c) noexcept {
    return c.group_begins_;
  }
  /// B(i, j) of two contacts, as the solver reads it: stored, or formed on demand (Cluster::contact_b).
  template <class T>
  static double contact_admittance(const Cluster<T>& c, int i, int j) noexcept {
    return c.contact_b(i, j);
  }
  /// What c's last step did not compute for the contacts outside its live set, filled in as the loops over
  /// every contact leave it (Cluster::complete_idle_contacts), so that a record holds the same quantities
  /// whichever contacts a step left out. No step reads them, so the cluster is not changed for the run.
  template <class T>
  static void complete(const Cluster<T>& c) noexcept {
    const_cast<Cluster<T>&>(c).complete_idle_contacts();
  }
  // ---- the live set's bound (cluster_live.hpp), read by test_live_set.cpp
  /// The sum of the rows' motion that the certificates are measured by, live_motion_ [m/s].
  template <class T>
  static double live_motion(const Cluster<T>& c) noexcept {
    return c.live_motion_;
  }
  /// What the step's first look goes by: at most the least end of an idle key's certificate (live_least_).
  template <class T>
  static double live_least(const Cluster<T>& c) noexcept {
    return c.live_least_;
  }
  /// The constants of the bound for term `term` of contact k (LiveReach); k is a contact of a key.
  template <class T>
  static const auto& live_reach(const Cluster<T>& c, int k, int term) noexcept {
    return c.live_reach_[at(live_contact(c, k).first + term)];
  }
  /// The compression contact k, outside the live set, stays below: past it its key comes back (floor).
  template <class T>
  static double live_floor(const Cluster<T>& c, int k) noexcept {
    return live_contact(c, k).floor;
  }
  /// The key that contact k is of (LiveKey: its certificate's ends).
  template <class T>
  static const auto& live_key(const Cluster<T>& c, int k) noexcept {
    return c.live_keys_[at(c.key_of_contact_[at(k)])];
  }
  /// The live set's record of contact k, a contact of a key.
  template <class T>
  static const auto& live_contact(const Cluster<T>& c, int k) noexcept {
    int i = live_key(c, k).first;
    while (c.live_contacts_[at(i)].contact != k) ++i;
    return c.live_contacts_[at(i)];
  }
  /// A cluster of a scene, whose parts are held const, to set its testing aids.
  template <class T>
  static Cluster<T>& mutable_cluster(const Cluster<T>& c) noexcept {
    return const_cast<Cluster<T>&>(c);
  }
  /// Bank b of c, to set its sleep in a test (KeyChord keeps its hammers to itself).
  template <class T>
  static ModalBank<T>* mutable_bank(Cluster<T>& c, int b) noexcept {
    return c.banks_[at(b)];
  }
  template <class T>
  static const ModalBank<T>* bank(const Cluster<T>& c, int b) noexcept {
    return c.banks_[at(b)];
  }
  template <class T>
  static const CBString<T>* string(const Cluster<T>& c, int s) noexcept {
    return c.strings_[at(s)].s;
  }

  // ---- per host row [0, host_ports)
  template <class T>
  static std::span<const double> R0H(const Cluster<T>& c) noexcept {
    return c.R0H_.first(at(c.n_hport_));
  }
  template <class T>
  static std::span<const double> rhs_h(const Cluster<T>& c) noexcept {
    return c.rhs_h_.first(at(c.n_hport_));
  }
  template <class T>
  static std::span<const double> delta0(const Cluster<T>& c) noexcept {
    return c.delta0_.first(at(c.n_hport_));
  }
  template <class T>
  static std::span<const double> delta(const Cluster<T>& c) noexcept {
    return c.delta_.first(at(c.n_hport_));
  }
  template <class T>
  static std::span<const double> ge(const Cluster<T>& c) noexcept {
    return c.ge_.first(at(c.n_hport_));
  }
  template <class T>
  static std::span<const double> ZH(const Cluster<T>& c) noexcept {
    return c.ZH_.first(at(c.n_hport_));
  }

  // ---- per solver port [0, solver_ports)
  template <class T>
  static std::span<const double> phi(const Cluster<T>& c) noexcept {
    return c.phi_.first(at(c.n_ports_));
  }
  template <class T>
  static std::span<const double> f_start(const Cluster<T>& c) noexcept {
    return c.f_start_.first(at(c.n_ports_));
  }
  template <class T>
  static std::span<const double> f_end(const Cluster<T>& c) noexcept {
    return c.f_end_.first(at(c.n_ports_));
  }
  template <class T>
  static std::span<const double> e_S(const Cluster<T>& c) noexcept {
    return c.e_S_.first(at(c.n_ports_));
  }

  // ---- per junction and per contact
  template <class T>
  static std::span<const double> lambda(const Cluster<T>& c) noexcept {
    return c.lambda_.first(at(c.n_junctions_));
  }
  template <class T>
  static std::span<const double> frel(const Cluster<T>& c) noexcept {
    return c.frel_.first(at(c.n_junctions_));
  }
  template <class T>
  static double junction_x(const Cluster<T>& c, int j) noexcept {
    return c.junctions_[at(j)].x;
  }
  template <class T>
  static std::span<const double> F(const Cluster<T>& c) noexcept {
    return c.F_.first(at(c.n_contacts_));
  }
  template <class T>
  static double contact_d(const Cluster<T>& c, int k) noexcept {
    return c.contacts_[at(k)].d;
  }
  template <class T>
  static double contact_F_prev(const Cluster<T>& c, int k) noexcept {
    return c.contacts_[at(k)].F_prev;
  }
  template <class T>
  static double contact_F_prev2(const Cluster<T>& c, int k) noexcept {
    return c.contacts_[at(k)].F_prev2;
  }

  // ---- the efforts' rows: bank b's ports, string s's interior ports
  template <class T>
  static double bank_eff(const Cluster<T>& c, int b, int p) noexcept {
    return c.bank_eff_[c.bank_row(b) + at(p)];
  }
  template <class T>
  static double bank_ext(const Cluster<T>& c, int b, int p) noexcept {
    return c.bank_ext_[c.bank_row(b) + at(p)];
  }
  template <class T>
  static double str_eff(const Cluster<T>& c, int s, int p) noexcept {
    return c.str_eff_[row(s, p, Cluster<T>::kMaxBankPorts)];
  }
  template <class T>
  static double str_ext(const Cluster<T>& c, int s, int p) noexcept {
    return c.str_ext_[row(s, p, Cluster<T>::kMaxBankPorts)];
  }

  // ---- the string slots, the host blocks
  template <class T>
  static double reaction(const Cluster<T>& c, int s) noexcept {
    return c.strings_[at(s)].reaction;
  }
  template <class T>
  static double vb0(const Cluster<T>& c, int s) noexcept {
    return c.strings_[at(s)].vb0;
  }
  template <class T>
  static int dash_port(const Cluster<T>& c, int s) noexcept {
    return c.strings_[at(s)].dash_port;
  }
  template <class T>
  static int host_updates(const Cluster<T>& c, int h) noexcept {
    return c.hosts_[at(h)].updates;
  }
  template <class T>
  static double host_pivot(const Cluster<T>& c, int h) noexcept {
    return c.hosts_[at(h)].min_pivot;
  }

  // ---- the clock, counters and flags the public API does not show
  template <class T>
  static int tick(const Cluster<T>& c) noexcept {
    return c.tick_;
  }
  template <class T>
  static int committed(const Cluster<T>& c) noexcept {
    return c.n_committed_;
  }
  template <class T>
  static int stale_rows(const Cluster<T>& c) noexcept {
    return c.n_stale_rows_;
  }
  template <class T>
  static bool deltas_fresh(const Cluster<T>& c) noexcept {
    return c.deltas_fresh_;
  }
  template <class T>
  static bool ext_pending(const Cluster<T>& c) noexcept {
    return c.string_ext_pending_;
  }

  // ---- the host update service's pending lists
  template <class T>
  static int pending(const Cluster<T>& c) noexcept {
    return c.n_pend_;
  }
  template <class T>
  static int pending_string(const Cluster<T>& c, int i) noexcept {
    return c.pend_list_[at(i)];
  }
  template <class T>
  static int pending_kind(const Cluster<T>& c, int s) noexcept {
    return c.pend_kind_[at(s)];
  }
  template <class T>
  static double pending_z(const Cluster<T>& c, int s) noexcept {
    return c.pend_z_[at(s)];
  }

  // ---- the assemblies: the states behind their outputs
  template <class T>
  static const ModalBank<T>& hammer(const KeyChord<T>& ch, int k) noexcept {
    return ch.hammers_[at(k)];
  }
  template <class T>
  static const CBString<T>& string(const KeyChord<T>& ch, int k, int i) noexcept {
    return ch.strings_[at(k)][at(i)];
  }
  template <class T>
  static bool caught(const KeyChord<T>& ch, int k) noexcept {
    return ch.caught_[at(k)];
  }
  template <class T>
  static double prev_gross(const KeyChord<T>& ch) noexcept {
    return ch.prev_gross_;
  }
  template <class T>
  static const ModalBank<T>& hammer(const BridgeKey<T>& key) noexcept {
    return key.hammer_;
  }
  template <class T>
  static const CBString<T>& string(const BridgeKey<T>& key, int i) noexcept {
    return key.strings_[at(i)];
  }
  template <class T>
  static bool caught(const BridgeKey<T>& key) noexcept {
    return key.caught_;
  }
  template <class T>
  static bool radiating(const BridgeKey<T>& key) noexcept {
    return key.radiating_;
  }
  template <class T>
  static double prev_gross(const BridgeKey<T>& key) noexcept {
    return key.prev_gross_;
  }
  template <class T>
  static bool caught(const StringKey<T>& key) noexcept {
    return key.caught_;
  }
  template <class T>
  static double prev_gross(const StringKey<T>& key) noexcept {
    return key.prev_gross_;
  }
  template <class T>
  static double c_full(const StringKey<T>& key, int i) noexcept {
    return key.c_full_[at(i)];
  }
  template <class T>
  static int outer(const StringKey<T>& key, int i) noexcept {
    return key.outer_[at(i)];
  }
  /// The mics' radiation carries (the previous end-of-step velocities' sums: bridge.hpp's radiate).
  template <class T>
  static std::span<const double> mic_carry(const TwoAxisBridge<T>& b) noexcept {
    return std::span<const double>(b.mic_carry_, at(std::clamp(b.mics_, 0, kMaxBoardMics)));
  }

  // ---- writes, for the self-test's injections only
  template <class T>
  static std::span<double> f_end_for_test(Cluster<T>& c) noexcept {
    return c.f_end_.first(at(c.n_ports_));
  }
  template <class T>
  static ContactState& contact_state_for_test(Cluster<T>& c, int k) noexcept {
    return c.contacts_[at(k)].state;
  }

 private:
  static std::size_t at(int i) noexcept { return static_cast<std::size_t>(i); }
  static std::size_t row(int owner, int port, int stride) noexcept {
    return static_cast<std::size_t>(owner) * static_cast<std::size_t>(stride) +
           static_cast<std::size_t>(port);
  }
};

}  // namespace bdsm

namespace bdsm::t21 {

/// How a recorded word reads: a double's bits, a float's bits (the low 32) or an integer.
enum class Word : std::uint8_t { f64, f32, i64 };

[[nodiscard]] constexpr const char* word_name(Word w) noexcept {
  switch (w) {
    case Word::f64:
      return "f64";
    case Word::f32:
      return "f32";
    case Word::i64:
      return "i64";
  }
  return "?";
}

/// Whether bits b of kind w are a NaN, from the bits alone: no floating-point comparison decides a
/// class, since flush-to-zero bends those (a subnormal compares equal to 0).
[[nodiscard]] constexpr bool is_nan(Word w, std::uint64_t b) noexcept {
  switch (w) {
    case Word::f64:
      return (b & 0x7ff0000000000000ULL) == 0x7ff0000000000000ULL && (b & 0x000fffffffffffffULL) != 0;
    case Word::f32:
      return (b & 0x7f800000ULL) == 0x7f800000ULL && (b & 0x007fffffULL) != 0;
    case Word::i64:
      return false;
  }
  return false;
}

/// When a quantity can be read where a job's outputs trail the cluster (the file comment's "Parts").
enum class Part : std::uint8_t {
  state,     ///< the cluster's side, the driver's: as its sample ends
  shown,     ///< the outputs of the sample a scene shows (Scene::show): once they are written
  trailing,  ///< state the trailing unit or the fold after the job carries: at a job's ends only
};
[[nodiscard]] constexpr const char* part_name(Part p) noexcept {
  switch (p) {
    case Part::state:
      return "state";
    case Part::shown:
      return "shown";
    case Part::trailing:
      return "trailing";
  }
  return "?";
}
/// A set of parts, a bit each.
using PartMask = unsigned;
[[nodiscard]] constexpr PartMask part_bit(Part p) noexcept { return 1U << static_cast<unsigned>(p); }
inline constexpr PartMask kAllParts =
    part_bit(Part::state) | part_bit(Part::shown) | part_bit(Part::trailing);

/// One quantity of a record: words [offset, offset + count) of kind word, named by its path, of part
/// `part`; `run` numbers the walk's part() call it is in (from 1; 0: in none, a state quantity).
struct Quantity {
  std::string name;
  Word word = Word::f64;
  std::size_t offset = 0;
  std::size_t count = 0;
  Part part = Part::state;
  std::uint32_t run = 0;
  bool compared = true;  ///< false: not held against the reference, which has it not or is not asked
                         ///< (frozen.hpp)
};

/// A record's quantities in their fixed order, and its size in words.
struct Layout {
  std::vector<Quantity> quantities;
  std::size_t words = 0;

  /// The quantity that holds word w (w < words).
  [[nodiscard]] std::size_t quantity_of(std::size_t w) const noexcept {
    const auto it = std::upper_bound(quantities.begin(), quantities.end(), w,
                                     [](std::size_t x, const Quantity& q) { return x < q.offset; });
    return it == quantities.begin() ? 0 : static_cast<std::size_t>(it - quantities.begin()) - 1;
  }
  /// The first quantity where this layout and o differ (name, kind or count), or the size of the
  /// shorter one if one is a prefix of the other, or quantities.size() if they are the same.
  [[nodiscard]] std::size_t first_difference(const Layout& o) const noexcept {
    const std::size_t n = std::min(quantities.size(), o.quantities.size());
    for (std::size_t i = 0; i < n; ++i) {
      const Quantity& a = quantities[i];
      const Quantity& b = o.quantities[i];
      if (a.name != b.name || a.word != b.word || a.count != b.count) return i;
    }
    return n;
  }
  [[nodiscard]] bool same_as(const Layout& o) const noexcept {
    return words == o.words && quantities.size() == o.quantities.size() &&
           first_difference(o) == quantities.size();
  }
};

// ---- the sinks ---------------------------------------------------------------------------------

/// The real type a reals_n getter returns (float or double): its words are that type's own bits.
template <class G>
using real_of = std::remove_cvref_t<std::invoke_result_t<G&, int>>;

/// Builds a layout: every quantity the walker visits, named "<path>.<field>". Allocates (once per
/// recorder).
class LayoutSink {
 public:
  explicit LayoutSink(Layout& l) : l_(l) {}

  void push(std::string_view part) { path_.emplace_back(part); }
  void push(std::string_view part, int index) { path_.push_back(std::string(part) + std::to_string(index)); }
  void pop() { path_.pop_back(); }
  /// The quantities body() visits are of part p (not nested).
  template <class F>
  void part(Part p, F&& body) {
    part_ = p;
    run_ = ++runs_;
    body();
    part_ = Part::state;
    run_ = 0;
  }

  void f64(const char* field, double /*x*/) { add(field, Word::f64, 1); }
  void i64(const char* field, long long /*x*/) { add(field, Word::i64, 1); }
  template <class G>
  void f64n(const char* field, int n, G&& /*get*/) {
    add(field, Word::f64, count(n));
  }
  template <class G>
  void i64n(const char* field, int n, G&& /*get*/) {
    add(field, Word::i64, count(n));
  }
  template <class F>
  void reals(const char* field, std::span<const F> s) {
    add(field, std::is_same_v<F, float> ? Word::f32 : Word::f64, s.size());
  }
  template <class G>
  void reals_n(const char* field, int n, G&& /*get*/) {
    add(field, std::is_same_v<real_of<G>, float> ? Word::f32 : Word::f64, count(n));
  }

 private:
  static std::size_t count(int n) noexcept { return n > 0 ? static_cast<std::size_t>(n) : 0; }
  void add(const char* field, Word w, std::size_t n) {
    std::string name;
    for (const std::string& p : path_) {
      name += p;
      name += '.';
    }
    name += field;
    l_.quantities.push_back(Quantity{std::move(name), w, l_.words, n, part_, run_});
    l_.words += n;
  }

  Layout& l_;
  std::vector<std::string> path_;
  Part part_ = Part::state;  // the part() call the walk is in
  std::uint32_t run_ = 0;    // its number, 0 outside one
  std::uint32_t runs_ = 0;   // the calls so far
};

/// The common part of the sinks that follow a layout: each quantity opened in the layout's order,
/// its kind and count checked; a mismatch stops the sink (ok() false), which never writes past the
/// layout. A sink of some parts (mask) passes over the others' quantities: a part() call's body is not
/// run, so nothing it would read is read; a state quantity's getter is not called. Derived (CRTP):
/// put(Word, bits) per word, close() after each quantity.
template <class D>
class CheckedSink {
 public:
  void push(std::string_view /*part*/) noexcept {}
  void push(std::string_view /*part*/, int /*index*/) noexcept {}
  void pop() noexcept {}
  template <class F>
  void part(Part p, F&& body) noexcept {
    const std::uint32_t run = ++runs_;
    if ((mask_ & part_bit(p)) != 0) {
      body();
      return;
    }
    while (q_ < l_->quantities.size() && l_->quantities[q_].run == run) ++q_;
  }

  void f64(const char* /*field*/, double x) noexcept {
    if (open(Word::f64, 1)) put(Word::f64, std::bit_cast<std::uint64_t>(x));
    close();
  }
  void i64(const char* /*field*/, long long x) noexcept {
    if (open(Word::i64, 1)) put(Word::i64, static_cast<std::uint64_t>(x));
    close();
  }
  template <class G>
  void f64n(const char* /*field*/, int n, G&& get) noexcept {
    if (open(Word::f64, n > 0 ? static_cast<std::size_t>(n) : 0))
      for (int i = 0; i < n; ++i) put(Word::f64, std::bit_cast<std::uint64_t>(static_cast<double>(get(i))));
    close();
  }
  template <class G>
  void i64n(const char* /*field*/, int n, G&& get) noexcept {
    if (open(Word::i64, n > 0 ? static_cast<std::size_t>(n) : 0))
      for (int i = 0; i < n; ++i) put(Word::i64, static_cast<std::uint64_t>(static_cast<long long>(get(i))));
    close();
  }
  template <class F>
  void reals(const char* /*field*/, std::span<const F> s) noexcept {
    if constexpr (std::is_same_v<F, float>) {
      if (open(Word::f32, s.size()))
        for (const float x : s) put(Word::f32, std::uint64_t{std::bit_cast<std::uint32_t>(x)});
    } else {
      if (open(Word::f64, s.size()))
        for (const double x : s) put(Word::f64, std::bit_cast<std::uint64_t>(x));
    }
    close();
  }
  /// n values get(i), each in its own type's bits (float: f32 words; double: f64): no conversion.
  template <class G>
  void reals_n(const char* /*field*/, int n, G&& get) noexcept {
    using F = real_of<G>;
    static_assert(std::is_same_v<F, float> || std::is_same_v<F, double>);
    const std::size_t count = n > 0 ? static_cast<std::size_t>(n) : 0;
    if constexpr (std::is_same_v<F, float>) {
      if (open(Word::f32, count))
        for (int i = 0; i < n; ++i) put(Word::f32, std::uint64_t{std::bit_cast<std::uint32_t>(get(i))});
    } else {
      if (open(Word::f64, count))
        for (int i = 0; i < n; ++i) put(Word::f64, std::bit_cast<std::uint64_t>(get(i)));
    }
    close();
  }

  /// Whether every quantity matched the layout and the walk visited all of them.
  [[nodiscard]] bool ok() const noexcept { return ok_ && q_ == l_->quantities.size(); }

 protected:
  explicit CheckedSink(const Layout& l, PartMask mask = kAllParts) noexcept : l_(&l), mask_(mask) {}

  const Layout* l_;
  PartMask mask_;           // the parts this sink takes
  std::size_t q_ = 0;       // the next quantity
  std::uint32_t runs_ = 0;  // the part() calls so far
  bool ok_ = true;
  bool open_ = false;  // a quantity is open (its words go to put)

 private:
  bool open(Word w, std::size_t n) noexcept {
    open_ = false;
    if (!ok_) return false;
    if (q_ >= l_->quantities.size()) {
      ok_ = false;
      return false;
    }
    const Quantity& q = l_->quantities[q_];
    if (q.word != w || q.count != n) {
      ok_ = false;
      return false;
    }
    if ((mask_ & part_bit(q.part)) == 0) {  // a state quantity where the sink takes other parts
      ++q_;
      return false;
    }
    if (!static_cast<D*>(this)->begin(q)) {
      ok_ = false;
      return false;
    }
    open_ = true;
    return true;
  }
  void put(Word w, std::uint64_t bits) noexcept { static_cast<D*>(this)->word(w, bits); }
  void close() noexcept {
    if (!open_) return;
    static_cast<D*>(this)->end(q_);
    open_ = false;
    ++q_;
  }
};

/// Writes a walk's words into a record laid out by its layout: those of `mask`'s parts, every other word
/// left as it was. Never allocates.
class FillSink final : public CheckedSink<FillSink> {
 public:
  FillSink(const Layout& l, std::span<std::uint64_t> out, PartMask mask = kAllParts) noexcept
      : CheckedSink(l, mask), out_(out) {}

  bool begin(const Quantity& q) noexcept {
    if (q.offset + q.count > out_.size()) return false;
    pos_ = q.offset;
    return true;
  }
  void word(Word /*w*/, std::uint64_t bits) noexcept { out_[pos_++] = bits; }
  void end(std::size_t /*q*/) noexcept {}

 private:
  std::span<std::uint64_t> out_;
  std::size_t pos_ = 0;
};

/// splitmix64's mixer over a running hash (Leg B's).
[[nodiscard]] constexpr std::uint64_t mix64(std::uint64_t h, std::uint64_t x) noexcept {
  std::uint64_t z = h ^ (x + 0x9E3779B97F4A7C15ULL + (h << 6) + (h >> 2));
  z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
  z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
  return z ^ (z >> 31);
}

/// A quantity's two hashes: nan1 takes every NaN as one value and every other bit as it is, signed zeros
/// included (Level 0's comparison); raw takes every bit, so that a difference in NaN bits alone shows apart.
struct QuantityHash {
  std::uint64_t nan1;
  std::uint64_t raw;

  /// Of a quantity of `count` words, none of them seen yet.
  explicit QuantityHash(std::size_t count = 0) noexcept
      : nan1(mix64(0x7432315265636f72ULL, count)), raw(nan1) {}
  void add(Word w, std::uint64_t bits) noexcept {
    raw = mix64(raw, bits);
    nan1 = mix64(nan1, is_nan(w, bits) ? 0x7ff8000000000000ULL : bits);
  }
};

/// Hashes each quantity of a walk into two words, out[2 q] = nan1 and out[2 q + 1] = raw (QuantityHash).
/// Never allocates.
class HashSink final : public CheckedSink<HashSink> {
 public:
  HashSink(const Layout& l, std::span<std::uint64_t> out) noexcept : CheckedSink(l), out_(out) {}

  bool begin(const Quantity& q) noexcept {
    if (2 * q_ + 1 >= out_.size()) return false;
    hash_ = QuantityHash(q.count);
    return true;
  }
  void word(Word w, std::uint64_t bits) noexcept { hash_.add(w, bits); }
  void end(std::size_t q) noexcept {
    out_[2 * q] = hash_.nan1;
    out_[2 * q + 1] = hash_.raw;
  }

 private:
  std::span<std::uint64_t> out_;
  QuantityHash hash_;
};

// ---- the plan and its walks ----------------------------------------------------------------------

/// The scene's objects, each once, in the records' order, with their names (the file comment).
/// Built from a scene's parts (allocates); walked per sample without allocating.
template <class T>
class RecordPlan {
 public:
  using A = ClusterTestAccess;

  explicit RecordPlan(const Parts<T>& p) {
    // Clusters: Parts', then the assemblies'; each cluster's groups' fast clusters after it.
    for (std::size_t i = 0; i < p.clusters.size(); ++i)
      add_cluster(p.clusters[i], "cluster" + std::to_string(i));
    for (std::size_t i = 0; i < p.chords.size(); ++i)
      add_cluster(&p.chords[i]->cluster(), "chord" + std::to_string(i) + ".cluster");
    for (std::size_t i = 0; i < p.bridge_keys.size(); ++i)
      add_cluster(&std::as_const(*p.bridge_keys[i]).cluster(), "bridge_key" + std::to_string(i) + ".cluster");
    for (std::size_t i = 0; i < p.string_keys.size(); ++i)
      add_cluster(&std::as_const(*p.string_keys[i]).cluster(), "string_key" + std::to_string(i) + ".cluster");
    // Banks and strings: each cluster's, then Parts', then the assemblies' not reached yet.
    for (std::size_t i = 0; i < clusters_.size(); ++i) {
      const Cluster<T>& c = *clusters_[i].c;
      for (int b = 0; b < A::banks(c); ++b)
        add_bank(A::bank(c, b), clusters_[i].name + ".bank" + std::to_string(b));
      for (int s = 0; s < A::strings(c); ++s)
        add_string(A::string(c, s), clusters_[i].name + ".string" + std::to_string(s));
    }
    for (std::size_t i = 0; i < p.banks.size(); ++i) add_bank(p.banks[i], "bank" + std::to_string(i));
    for (std::size_t i = 0; i < p.strings.size(); ++i) add_string(p.strings[i], "string" + std::to_string(i));
    for (std::size_t i = 0; i < p.chords.size(); ++i) {
      const KeyChord<T>& ch = *p.chords[i];
      if (!ch.ready()) continue;
      for (int k = 0; k < ch.spec().keys; ++k) {
        const std::string key = "chord" + std::to_string(i) + ".key" + std::to_string(k);
        add_bank(&A::hammer(ch, k), key + ".hammer");
        for (int u = 0; u < 2 * ch.spec().key[k].unison; ++u)
          add_string(&A::string(ch, k, u), key + ".string" + std::to_string(u));
      }
    }
    for (std::size_t i = 0; i < p.bridge_keys.size(); ++i) {
      const BridgeKey<T>& key = *p.bridge_keys[i];
      const std::string name = "bridge_key" + std::to_string(i);
      add_bank(&A::hammer(key), name + ".hammer");
      if (key.ready())
        for (int u = 0; u < 2 * key.spec().key.unison; ++u)
          add_string(&A::string(key, u), name + ".string" + std::to_string(u));
    }
    for (std::size_t i = 0; i < p.string_keys.size(); ++i) {
      const StringKey<T>& key = *p.string_keys[i];
      const std::string name = "string_key" + std::to_string(i);
      add_bank(&key.hammer(), name + ".hammer");
      add_bank(&key.board(), name + ".board");
      if (key.ready())
        for (int u = 0; u < key.spec().unison; ++u)
          for (int q = 0; q < 2; ++q)
            add_string(&key.string(u, q), name + ".string" + std::to_string(2 * u + q));
    }
    for (const ModalBank<T>* b : p.hammers) add_bank(b, "hammer" + std::to_string(banks_.size()));
    for (const ModalBank<T>* b : p.key_hammers) add_bank(b, "key_hammer" + std::to_string(banks_.size()));
    // The assemblies; the bridges, tails and dampers, Parts' and the assemblies'.
    chords_ = p.chords;
    bridge_keys_.assign(p.bridge_keys.begin(), p.bridge_keys.end());
    string_keys_.assign(p.string_keys.begin(), p.string_keys.end());
    for (std::size_t i = 0; i < p.bridges.size(); ++i) add_bridge(p.bridges[i], "bridge" + std::to_string(i));
    for (std::size_t i = 0; i < p.chords.size(); ++i)
      add_bridge(&p.chords[i]->bridge(), "chord" + std::to_string(i) + ".bridge");
    for (std::size_t i = 0; i < p.bridge_keys.size(); ++i)
      add_bridge(&std::as_const(*p.bridge_keys[i]).bridge(), "bridge_key" + std::to_string(i) + ".bridge");
    for (std::size_t i = 0; i < p.tails.size(); ++i) add_tail(p.tails[i], "tail" + std::to_string(i));
    for (std::size_t i = 0; i < p.bridge_keys.size(); ++i)
      add_tail(&std::as_const(*p.bridge_keys[i]).tail(), "bridge_key" + std::to_string(i) + ".tail");
    for (std::size_t i = 0; i < p.dampers.size(); ++i)
      add_damper(p.dampers[i].driver, p.dampers[i].strings, "dampers" + std::to_string(i));
    for (std::size_t i = 0; i < p.string_keys.size(); ++i)
      add_damper(&std::as_const(*p.string_keys[i]).damper(), 2 * p.string_keys[i]->spec().unison,
                 "string_key" + std::to_string(i) + ".damper");
    float_outputs_ = p.float_outputs;
    double_outputs_ = p.double_outputs;
    audit_outputs_ = p.audit_outputs;
    observed_ = p.observed;
  }

  /// The objects' names, in the records' order (a report's legend).
  [[nodiscard]] std::size_t clusters() const noexcept { return clusters_.size(); }
  [[nodiscard]] std::size_t banks() const noexcept { return banks_.size(); }
  [[nodiscard]] std::size_t strings() const noexcept { return strings_.size(); }
  /// The top-level clusters (not a group's fast cluster): the ones whose clocks bound a job.
  template <class F>
  void for_each_top_cluster(F&& f) const {
    for (const ClusterEntry& e : clusters_)
      if (!e.c->owned_by_host()) f(*e.c);
  }

  /// An audited sample's records before its step (after its events): T3's energies.
  template <class S>
  void walk_begin(S& s) const {
    for (const ClusterEntry& e : clusters_) {
      if (e.c->owned_by_host()) continue;  // a fast cluster's energy is its host's
      s.push(e.name);
      s.f64("energy_before", e.c->energy());
      s.pop();
    }
    for (std::size_t i = 0; i < chords_.size(); ++i) {
      s.push("chord", static_cast<int>(i));
      s.f64("energy_before", chords_[i]->ready() ? chords_[i]->energy() : 0.0);
      s.pop();
    }
    for (std::size_t i = 0; i < bridge_keys_.size(); ++i) {
      const BridgeKey<T>& k = *bridge_keys_[i];
      s.push("bridge_key", static_cast<int>(i));
      s.f64("energy_before", k.ready() ? k.energy() : 0.0);
      s.part(Part::trailing, [&] { s.f64("fdn_energy_before", k.ready() ? k.fdn_energy() : 0.0); });
      s.pop();
    }
    for (std::size_t i = 0; i < string_keys_.size(); ++i) {
      s.push("string_key", static_cast<int>(i));
      s.f64("energy_before", string_keys_[i]->ready() ? string_keys_[i]->energy() : 0.0);
      s.pop();
    }
  }

  /// A sample's records after its step and tail (a plain sample's are the final states too).
  template <class S>
  void walk_end(S& s, bool audited) const {
    for (const ClusterEntry& e : clusters_) {
      s.push(e.name);
      cluster(s, e, audited);
      s.pop();
    }
    for (const BankEntry& e : banks_) {
      s.push(e.name);
      bank(s, *e.b, audited);
      s.pop();
    }
    for (const StringEntry& e : strings_) {
      s.push(e.name);
      string(s, *e.s, audited);
      s.pop();
    }
    for (std::size_t i = 0; i < chords_.size(); ++i) {
      s.push("chord", static_cast<int>(i));
      chord(s, *chords_[i], audited);
      s.pop();
    }
    for (std::size_t i = 0; i < bridge_keys_.size(); ++i) {
      s.push("bridge_key", static_cast<int>(i));
      bridge_key(s, *bridge_keys_[i], audited);
      s.pop();
    }
    for (std::size_t i = 0; i < string_keys_.size(); ++i) {
      s.push("string_key", static_cast<int>(i));
      string_key(s, *string_keys_[i], audited);
      s.pop();
    }
    for (const BridgeEntry& e : bridges_) {
      s.push(e.name);
      bridge(s, *e.b);
      s.pop();
    }
    for (const TailEntry& e : tails_) {
      s.push(e.name);
      tail(s, *e.t, audited);
      s.pop();
    }
    for (const DamperEntry& e : dampers_) {
      s.push(e.name);
      damper(s, *e.d, e.strings);
      s.pop();
    }
    s.push("outputs");
    s.part(Part::shown, [&] { outputs(s, audited); });
    s.pop();
    computed(s, audited);
  }

 private:
  /// The outputs of the sample the scene shows: its floats, its doubles, on an audited sample its audits,
  /// and the assemblies' outputs in double, before their cast (process()'s observer, P3.3 on): the cast
  /// to float hides the differences of the doubles it rounds (ADR-0003 2.4 item 9).
  template <class S>
  void outputs(S& s, bool audited) const {
    for (std::size_t i = 0; i < float_outputs_.size(); ++i) {
      s.push("float", static_cast<int>(i));
      s.reals("values", float_outputs_[i]);
      s.pop();
    }
    for (std::size_t i = 0; i < double_outputs_.size(); ++i) {
      s.push("double", static_cast<int>(i));
      s.reals("values", double_outputs_[i]);
      s.pop();
    }
    if (audited)
      for (std::size_t i = 0; i < audit_outputs_.size(); ++i) {
        s.push("audit", static_cast<int>(i));
        s.reals("values", audit_outputs_[i]);
        s.pop();
      }
    for (std::size_t i = 0; i < observed_.size(); ++i) {
      s.push("observed", static_cast<int>(i));
      s.reals("values", observed_[i]);
      s.pop();
    }
  }

  /// What the accessors compute from the states on access (the energies, a bank's port
  /// displacements, a bridge's volume velocity), under each object's own name but after every
  /// state and stored record: a state that differs is named as itself, not as an energy or a
  /// displacement computed from it at the same sample.
  template <class S>
  void computed(S& s, bool audited) const {
    for (const ClusterEntry& e : clusters_)
      if (audited && !e.c->owned_by_host()) {  // a fast cluster's energy is its host's
        s.push(e.name);
        s.f64("energy_after", e.c->energy());
        s.pop();
      }
    for (const BankEntry& e : banks_) {
      s.push(e.name);
      bank_computed(s, *e.b, audited);
      s.pop();
    }
    for (const StringEntry& e : strings_) {
      if (!e.s->initialized()) continue;
      s.push(e.name);
      if (audited) s.f64("energy", e.s->energy());
      s.push("bank");
      bank_computed(s, e.s->bank(), audited);
      s.pop();
      s.pop();
    }
    if (audited) {
      for (std::size_t i = 0; i < chords_.size(); ++i)
        if (chords_[i]->ready()) {
          s.push("chord", static_cast<int>(i));
          s.f64("energy_after", chords_[i]->energy());
          s.pop();
        }
      for (std::size_t i = 0; i < bridge_keys_.size(); ++i)
        if (bridge_keys_[i]->ready()) {
          s.push("bridge_key", static_cast<int>(i));
          s.f64("energy_after", bridge_keys_[i]->energy());
          s.part(Part::trailing, [&] { s.f64("fdn_energy_after", bridge_keys_[i]->fdn_energy()); });
          s.pop();
        }
      for (std::size_t i = 0; i < string_keys_.size(); ++i)
        if (string_keys_[i]->ready()) {
          s.push("string_key", static_cast<int>(i));
          s.f64("energy_after", string_keys_[i]->energy());
          s.pop();
        }
    }
    for (const BridgeEntry& e : bridges_)
      if (e.b->ready() && e.b->volume_velocity_available()) {
        s.push(e.name);
        s.f64("volume_velocity", e.b->volume_velocity());
        s.pop();
      }
    for (const TailEntry& e : tails_)
      if (e.t->ready()) {
        s.push(e.name);
        // The network's stored energy: a sum over every line slot and section store, the FDN's
        // state as far as an accessor shows it (FdnTail's lines are private and not befriended).
        s.part(Part::trailing, [&] { s.f64("energy", e.t->energy()); });
        s.pop();
      }
  }

  struct ClusterEntry {
    const Cluster<T>* c;
    std::string name;
    std::vector<std::pair<int, int>> bank_rows;    // (bank, port) of every bank port
    std::vector<std::pair<int, int>> string_rows;  // (string, interior port) of every string
  };
  struct BankEntry {
    const ModalBank<T>* b;
    std::string name;
  };
  struct StringEntry {
    const CBString<T>* s;
    std::string name;
  };
  struct BridgeEntry {
    const TwoAxisBridge<T>* b;
    std::string name;
  };
  struct TailEntry {
    const HighBandTail<T>* t;
    std::string name;
  };
  struct DamperEntry {
    const DamperDriver<T>* d;
    int strings;
    std::string name;
  };

  void add_cluster(const Cluster<T>* c, const std::string& name) {
    if (c == nullptr) return;
    for (const ClusterEntry& e : clusters_)
      if (e.c == c) return;
    ClusterEntry e{c, name, {}, {}};
    for (int b = 0; b < A::banks(*c); ++b) {
      const ModalBank<T>* bank = A::bank(*c, b);
      const int ports = bank != nullptr ? bank->ports() : 0;
      for (int p = 0; p < ports; ++p) e.bank_rows.emplace_back(b, p);
    }
    for (int s = 0; s < A::strings(*c); ++s) {
      const CBString<T>* str = A::string(*c, s);
      const int ports = str != nullptr && str->initialized()
                            ? std::min(str->interior_ports(), Cluster<T>::kMaxBankPorts)
                            : 0;
      for (int p = 0; p < ports; ++p) e.string_rows.emplace_back(s, p);
    }
    clusters_.push_back(std::move(e));
    for (int g = 0; g < c->substep_groups(); ++g)
      add_cluster(c->substep_group(g).fast(), name + ".group" + std::to_string(g) + ".fast");
  }
  void add_bank(const ModalBank<T>* b, const std::string& name) {
    if (b == nullptr) return;
    for (const BankEntry& e : banks_)
      if (e.b == b) return;
    banks_.push_back(BankEntry{b, name});
  }
  void add_string(const CBString<T>* s, const std::string& name) {
    if (s == nullptr) return;
    for (const StringEntry& e : strings_)
      if (e.s == s) return;
    strings_.push_back(StringEntry{s, name});
  }
  void add_bridge(const TwoAxisBridge<T>* b, const std::string& name) {
    if (b == nullptr) return;
    for (const BridgeEntry& e : bridges_)
      if (e.b == b) return;
    bridges_.push_back(BridgeEntry{b, name});
    if (b->ready()) add_bank(&b->board(), name + ".board");
  }
  void add_tail(const HighBandTail<T>* t, const std::string& name) {
    if (t == nullptr) return;
    for (const TailEntry& e : tails_)
      if (e.t == t) return;
    tails_.push_back(TailEntry{t, name});
  }
  void add_damper(const DamperDriver<T>* d, int strings, const std::string& name) {
    if (d == nullptr) return;
    for (const DamperEntry& e : dampers_)
      if (e.d == d) return;
    dampers_.push_back(DamperEntry{d, strings, name});
  }

  template <class S>
  static void cluster(S& s, const ClusterEntry& e, bool audited) {
    const Cluster<T>& c = *e.c;
    const int C = c.contacts();
    const int J = A::junctions(c);
    const int S_ = A::strings(c);
    A::complete(c);  // phi and the contacts' telemetry, of the contacts outside the live set too
    s.i64("sample_time", c.sample_time());
    s.i64("tick", A::tick(c));
    s.i64("prepared", c.prepared() ? 1 : 0);
    s.reals("R0H", A::R0H(c));
    s.reals("rhs_h", A::rhs_h(c));
    s.reals("delta0", A::delta0(c));
    s.reals("delta", A::delta(c));
    s.reals("ge", A::ge(c));
    s.reals("Z_H", A::ZH(c));
    s.reals("phi", A::phi(c));
    s.reals("f_start", A::f_start(c));
    s.reals("f_end", A::f_end(c));
    s.reals("e_S", A::e_S(c));
    s.reals("lambda", A::lambda(c));
    s.reals("frel", A::frel(c));
    s.f64n("junction.x", J, [&](int j) { return A::junction_x(c, j); });
    s.reals("F", A::F(c));
    s.f64n("contact.force", C, [&](int k) { return c.contact_state(k).force; });
    s.f64n("contact.compression", C, [&](int k) { return c.contact_state(k).compression; });
    s.f64n("contact.rate", C, [&](int k) { return c.contact_state(k).rate; });
    s.i64n("contact.iterations", C, [&](int k) { return c.contact_state(k).iterations; });
    s.i64n("contact.active", C, [&](int k) { return c.contact_state(k).active ? 1 : 0; });
    s.i64n("contact.converged", C, [&](int k) { return c.contact_state(k).converged ? 1 : 0; });
    s.f64n("contact.start_compression", C, [&](int k) { return c.contact_state(k).start_compression; });
    s.f64n("contact.free_increment", C, [&](int k) { return c.contact_state(k).free_increment; });
    s.f64n("contact.half_T_b", C, [&](int k) { return c.contact_state(k).half_T_b; });
    s.f64n("contact.warm_start", C, [&](int k) { return c.contact_state(k).warm_start; });
    s.i64n("contact.row_fresh", C, [&](int k) { return c.contact_row_fresh(k) ? 1 : 0; });
    s.f64n("contact.d", C, [&](int k) { return A::contact_d(c, k); });
    s.f64n("contact.F_prev", C, [&](int k) { return A::contact_F_prev(c, k); });
    s.f64n("contact.F_prev2", C, [&](int k) { return A::contact_F_prev2(c, k); });
    const auto nb = static_cast<int>(e.bank_rows.size());
    const auto ns = static_cast<int>(e.string_rows.size());
    s.f64n("bank_row.effort", nb, [&](int i) {
      return A::bank_eff(c, e.bank_rows[static_cast<std::size_t>(i)].first,
                         e.bank_rows[static_cast<std::size_t>(i)].second);
    });
    s.f64n("bank_row.external", nb, [&](int i) {
      return A::bank_ext(c, e.bank_rows[static_cast<std::size_t>(i)].first,
                         e.bank_rows[static_cast<std::size_t>(i)].second);
    });
    s.f64n("string_row.effort", ns, [&](int i) {
      return A::str_eff(c, e.string_rows[static_cast<std::size_t>(i)].first,
                        e.string_rows[static_cast<std::size_t>(i)].second);
    });
    s.f64n("string_row.external", ns, [&](int i) {
      return A::str_ext(c, e.string_rows[static_cast<std::size_t>(i)].first,
                        e.string_rows[static_cast<std::size_t>(i)].second);
    });
    s.f64n("string_slot.reaction", S_, [&](int k) { return A::reaction(c, k); });
    s.f64n("string_slot.vb0", S_, [&](int k) { return A::vb0(c, k); });
    s.i64n("string_slot.dash_port", S_, [&](int k) { return A::dash_port(c, k); });
    s.i64n("host.updates", A::hosts(c), [&](int h) { return A::host_updates(c, h); });
    s.f64n("host.min_pivot", A::hosts(c), [&](int h) { return A::host_pivot(c, h); });
    // The update service's pending lists: the staged strings in staging order (then -1), each
    // string's kind, and its staged Z where it is staged (else 0).
    const int pend = A::pending(c);
    s.i64("pending.count", pend);
    s.i64n("pending.list", S_, [&](int i) { return i < pend ? A::pending_string(c, i) : -1; });
    s.i64n("pending.kind", S_, [&](int k) { return A::pending_kind(c, k); });
    s.f64n("pending.z", S_, [&](int k) { return A::pending_kind(c, k) != 0 ? A::pending_z(c, k) : 0.0; });
    s.i64("counter.newton_failures", static_cast<long long>(c.newton_failures()));
    s.i64("counter.newton_iterations", static_cast<long long>(c.newton_iterations()));
    s.i64("counter.law_evaluations", static_cast<long long>(c.contact_law_evaluations()));
    s.i64("counter.fallback_sweeps", static_cast<long long>(c.contact_fallback_sweeps()));
    s.i64("counter.freezes", static_cast<long long>(c.contact_freezes()));
    s.i64("counter.glues", static_cast<long long>(c.contact_glues()));
    s.i64("counter.unverified", static_cast<long long>(c.contact_unverified()));
    s.i64("counter.last_solves", c.substep_last_solves());
    s.i64("counter.max_solves", c.substep_max_solves());
    s.i64("counter.staged", c.staged_strings());
    s.i64("counter.host_updates", static_cast<long long>(c.host_updates()));
    s.i64("counter.committed", A::committed(c));
    s.i64("counter.stale_rows", A::stale_rows(c));
    s.i64("flag.deltas_fresh", A::deltas_fresh(c) ? 1 : 0);
    s.i64("flag.ext_pending", A::ext_pending(c) ? 1 : 0);
    s.f64("host_min_pivot", c.host_min_pivot());
    const HostUpdateReport& hu = c.last_host_update();
    s.i64("host_update.sample", hu.sample);
    s.i64("host_update.strings", hu.strings);
    s.i64("host_update.rows", hu.rows);
    s.i64("host_update.rank_one_rows", hu.rank_one_rows);
    s.i64("host_update.woodbury_rows", hu.woodbury_rows);
    s.i64("host_update.rebuilt_blocks", hu.rebuilt_blocks);
    s.i64("host_update.topology_rebuild", hu.topology_rebuild ? 1 : 0);
    s.i64("host_update.junctions_refactored", hu.junctions_refactored ? 1 : 0);
    s.i64("host_update.contact_rows", hu.contact_rows);
    s.i64("host_update.contact_diagonals", hu.contact_diagonals);
    s.f64("host_update.min_denominator", hu.min_denominator);
    s.f64("host_update.parametric_work", hu.parametric_work);
    if (audited) {
      const ClusterAudit& au = c.last_audit();
      s.f64("audit.dissipated", au.dissipated);
      s.f64("audit.ext_work", au.ext_work);
      s.f64("audit.constraint_work", au.constraint_work);
      s.f64("audit.contact_dissipated", au.contact_dissipated);
      s.f64("audit.contact_actual_dissipated", au.contact_actual_dissipated);
      s.f64("audit.contact_actual_dissipated_min", au.contact_actual_dissipated_min);
      s.f64("audit.gross_work", au.gross_work);
      s.f64("audit.prediction_error", au.prediction_error);
      s.f64("audit.high_band_dissipated", au.high_band_dissipated);
      s.f64("audit.damper_dissipated", au.damper_dissipated);
      s.f64("audit.parametric_work", au.parametric_work);
    }
    for (int g = 0; g < c.substep_groups(); ++g) {
      s.push("group", g);
      group(s, c.substep_group(g), audited);
      s.pop();
    }
  }

  template <class S>
  static void group(S& s, const SubstepGroup<T>& g, bool audited) {
    s.i64("initialized", g.initialized() ? 1 : 0);
    if (!g.initialized()) return;
    const int K = std::clamp(g.substeps(), 1, SubstepString<T>::kMaxSteps);
    s.i64("substeps", g.substeps());
    s.i64("strings", g.strings());
    s.i64("last_runs", g.last_runs());
    s.i64("last_active", g.last_active() ? 1 : 0);
    s.i64("last_failed", g.last_failed() ? 1 : 0);
    s.i64("runs", static_cast<long long>(g.runs()));
    s.i64("max_runs", g.max_runs());
    s.i64("idle_steps", static_cast<long long>(g.idle_steps()));
    s.i64("active_steps", static_cast<long long>(g.active_steps()));
    s.i64("failures", static_cast<long long>(g.failures()));
    s.i64("commits", static_cast<long long>(g.commits()));
    for (int i = 0; i < g.strings() && i < SubstepGroup<T>::kMaxStrings; ++i) {
      const SubstepString<T>& st = g.string(i);
      constexpr int P = SubstepString<T>::kMaxPorts;
      s.push("string", i);
      s.f64("impedance", g.impedance(i));
      s.f64("gamma", g.gamma(i));
      s.i64("dashpot_engaged", g.dashpot_engaged(i) ? 1 : 0);
      s.i64("fast", st.fast);
      s.i64("outer", st.outer);
      s.i64("modes", st.modes);
      s.i64("ports", st.ports);
      s.i64("dport", st.dport);
      s.i64("engaged", st.engaged ? 1 : 0);
      s.i64("stale", st.stale ? 1 : 0);
      // The idle relation's sums: a running dashpot's. (Without one a quiet key keeps them too, and the idle
      // path forms them when it needs them.)
      s.i64("cached", st.cached && st.engaged ? 1 : 0);
      s.f64("held.vhat", st.vhat);
      s.f64("held.vhat_prev", st.vhat_prev);
      s.f64("held.vrun", st.vrun);
      s.f64("held.vjudged", st.vjudged);
      s.f64("e_rel", st.e_rel);
      s.f64("flowb0", st.flowb0);
      s.f64("eacc", st.eacc);
      s.f64("xnext", st.cached && st.engaged ? st.xnext : 0.0);
      s.i64("edits", st.edits);
      s.i64("coeffs", st.coeffs);
      s.f64("slow.T", st.slow.T);
      s.f64("slow.m_bb", st.slow.m_bb);
      s.f64("slow.k_bb", st.slow.k_bb);
      s.f64("slow.schur_mass", st.slow.schur_mass);
      s.f64("slow.residual_mass", st.slow.residual_mass);
      s.f64("slow.Z", st.slow.Z);
      s.f64("slow.R0", g.relation(i));  // the last step's: a quiet key's record holds the coming one's
      s.f64("slow.u_b", st.slow.u_b);
      s.f64("slow.v_b", st.slow.v_b);
      s.f64("slow.v_b_now", st.slow.v_b_now);
      s.f64("relation.mc2", st.mc2);
      s.f64("relation.xr", st.xr);
      s.f64("relation.psid", st.psid);
      s.f64("relation.ydd", st.ydd);
      s.f64("relation.xr0", st.xr0);
      s.f64("relation.dterm", st.dterm);
      s.f64n("relation.W", P, [&](int j) { return st.W[j]; });
      s.f64n("relation.R", P, [&](int j) { return st.R[j]; });
      s.f64n("relation.G", P, [&](int j) { return st.G[j]; });
      s.f64n("relation.G0", P, [&](int j) { return st.G0[j]; });
      s.f64n("relation.psi", P, [&](int j) { return st.psi[j]; });
      s.f64n("relation.ext", P, [&](int j) { return st.ext[j]; });
      s.f64n("relation.Y", P * (K + 1), [&](int j) { return st.Y[j / (K + 1)][j % (K + 1)]; });
      s.f64n("relation.ell", K, [&](int j) { return st.ell[j]; });
      const int M = st.efforts(K);  // K, or a pair's 2 K
      s.f64n("relation.pij", M, [&](int j) { return st.pij[j]; });
      s.f64n("relation.ku", M, [&](int j) { return st.ku[j]; });
      s.f64n("relation.er", M, [&](int j) { return st.er[j]; });
      s.f64n("relation.rbd", M, [&](int j) { return st.rbd[j]; });
      s.f64n("relation.pj", M, [&](int j) { return st.pj[j]; });
      if (st.points > 1) {  // what a pair has beside
        constexpr int R = SubstepString<T>::kMaxSteps;
        s.f64("relation.ydd2", st.ydd2);
        s.f64n("relation.ell_pair", 2 * K, [&](int j) { return st.ell[(1 + j / K) * R + j % K]; });
        s.f64("dash.other.g", st.dash.other.g);
        s.f64("dash.other.G_d", st.dash.other.G_d);
        s.f64("dash.other.f0", st.dash.other.f0);
        s.f64("dash.other.s", st.dash.other.s);
      }
      s.i64("dash.port", st.dash.port);
      s.f64("dash.c", st.dash.c);
      s.f64("dash.g", st.dash.g);
      s.f64("dash.G_d", st.dash.G_d);
      s.f64("dash.f0", st.dash.f0);
      s.f64("dash.s", st.dash.s);
      s.reals("snapshot.q0", std::span<const T>(st.q0));
      s.reals("snapshot.v0", std::span<const T>(st.v0));
      if (audited) {
        s.f64("audit.qd", st.qd);
        s.f64("audit.drun", st.drun);
        s.f64("audit.cross", st.cross);
        s.f64("audit.ddrun", st.ddrun);
        s.f64("audit.dcross", st.dcross);
        s.reals("audit.rho", std::span<const double>(st.rho));
        s.reals("audit.vscr", std::span<const double>(st.vscr));
      }
      s.pop();
    }
    const Cluster<T>* fast = g.fast();
    const int contacts = fast != nullptr ? std::min(fast->contacts(), SubstepGroup<T>::kMaxContacts) : 0;
    for (int k = 0; k < contacts; ++k) {
      const SubstepContact& rc = g.run_contact(k);
      s.push("run_contact", k);
      s.f64("mean_force", g.mean_force(k));
      s.i64("substeps", g.contact_substeps(k));
      s.f64n("F", K, [&](int j) { return rc.F[j]; });
      s.f64n("xs", K, [&](int j) { return rc.xs[j]; });
      s.f64n("xe", K, [&](int j) { return rc.xe[j]; });
      s.f64n("d", K + 1, [&](int j) { return rc.d[j]; });
      s.f64("run.mean_force", rc.mean_force);
      s.i64("run.on_substeps", rc.on_substeps);
      s.f64("run.d0", rc.d0);
      s.f64("run.F_prev", rc.F_prev);
      s.f64("run.F_prev2", rc.F_prev2);
      s.f64("run.rate0",
            g.last_active() ? rc.rate0 : 0.0);  // the predicate's, which a quiet key does not ask
      const int terms = std::clamp(rc.n_str, 0, SubstepContact::kMaxTerms);
      s.i64("run.terms", rc.n_str);
      s.i64n("term.string", terms, [&](int t) { return rc.str[t]; });
      s.i64n("term.port", terms, [&](int t) { return rc.port[t]; });
      s.f64n("term.coeff", terms, [&](int t) { return rc.coeff[t]; });
      s.f64n("term.w_abs", terms, [&](int t) { return rc.w_abs[t]; });
      s.f64n("term.w_jump", terms, [&](int t) { return rc.w_jump[t]; });
      s.f64n("term.c_psi", terms, [&](int t) { return rc.c_psi[t]; });
      s.pop();
    }
  }

  // A mode's position and velocity as stored, in T: position(n, m) and velocity(n, m) hand the
  // column to m, which reads it as it is. position(n) converts a float to double, a conversion
  // flush-to-zero flushes (FPCR.FZ), so a float subnormal would read as 0.
  static T mode_q(const ModalBank<T>& b, int n) noexcept {
    T x{};
    (void)b.position(n, [&x](const auto& col, std::size_t i) noexcept -> T {
      x = col[i];
      return x;
    });
    return x;
  }
  static T mode_v(const ModalBank<T>& b, int n) noexcept {
    T x{};
    (void)b.velocity(n, [&x](const auto& col, std::size_t i) noexcept -> T {
      x = col[i];
      return x;
    });
    return x;
  }

  template <class S>
  static void bank(S& s, const ModalBank<T>& b, bool audited) {
    s.i64("initialized", b.initialized() ? 1 : 0);
    if (!b.initialized()) return;
    const int P = b.ports();
    const int E = b.elements();
    s.i64("asleep", b.asleep() ? 1 : 0);
    // The states first: a difference in a mode is named as the mode.
    s.reals_n("q", b.modes(), [&](int n) { return mode_q(b, n); });
    s.reals_n("v", b.modes(), [&](int n) { return mode_v(b, n); });
    s.f64n("flow_now", P, [&](int p) { return b.flow_now(p); });
    s.f64n("flow_free", P, [&](int p) { return b.flow_free(p); });
    s.f64n("flow_end", P, [&](int p) { return b.flow_end(p); });
    s.f64n("external_effort", P, [&](int p) { return b.external_effort(p); });
    s.f64n("element.position", E, [&](int i) { return b.element_position(i); });
    s.f64n("element.velocity", E, [&](int i) { return b.element_velocity(i); });
    s.f64n("element.drive", E, [&](int i) { return b.element_drive(i); });
    if (audited) {
      const BankStepAudit& au = b.last_audit();
      s.f64("audit.dissipated", au.dissipated);
      s.f64("audit.port_work", au.port_work);
      s.f64("audit.ext_work", au.ext_work);
      s.f64("audit.gross_work", au.gross_work);
      s.f64("audit.discarded", au.discarded);
      s.f64("audit.element_dissipated", au.element_dissipated);
    }
  }
  template <class S>
  static void bank_computed(S& s, const ModalBank<T>& b, bool audited) {
    if (!b.initialized()) return;
    s.f64n("port_displacement", b.ports(), [&](int p) { return b.port_displacement(p); });
    if (audited) {
      s.f64("energy", b.energy());
      s.f64n("element.energy", b.elements(), [&](int i) { return b.element_energy(i); });
    }
  }

  template <class S>
  static void string(S& s, const CBString<T>& x, bool audited) {
    s.i64("initialized", x.initialized() ? 1 : 0);
    if (!x.initialized()) return;
    const int I = x.interior_ports();
    s.f64("u_b", x.u_b());
    s.f64("v_b", x.v_b());
    s.f64("v_b_start", x.v_b_start());
    s.f64("R0", x.R0());
    s.f64("Z", x.Z());
    s.f64n("flow_now", I, [&](int i) { return x.flow_now(i); });
    s.f64n("flow_end", I, [&](int i) { return x.flow_end(i); });
    s.f64n("ftilde", I, [&](int i) { return x.ftilde(i); });
    s.f64n("G", I, [&](int i) { return x.G(i); });
    s.i64("dashpot_port", x.dashpot_port());
    s.f64("dashpot", x.dashpot());
    s.f64("dashpot_gain", x.dashpot_gain());
    s.i64("dashpot_engaged", x.dashpot_engaged() ? 1 : 0);
    const CBDashpot& d = x.dashpot_state();
    s.i64("dash.port", d.port);
    s.f64("dash.c", d.c);
    s.f64("dash.g", d.g);
    s.f64("dash.G_d", d.G_d);
    s.f64("dash.f0", d.f0);
    s.f64("dash.s", d.s);
    if (d.pair) {
      s.f64("dash.other.g", d.other.g);
      s.f64("dash.other.G_d", d.other.G_d);
      s.f64("dash.other.f0", d.other.f0);
      s.f64("dash.other.s", d.other.s);
    }
    s.push("bank");
    bank(s, x.bank(), audited);
    s.pop();
  }

  template <class S>
  static void chord(S& s, const KeyChord<T>& ch, bool audited) {
    s.i64("ready", ch.ready() ? 1 : 0);
    if (!ch.ready()) return;
    s.i64("newton_failures", static_cast<long long>(ch.newton_failures()));
    s.i64n("caught", ch.spec().keys, [&](int k) { return A::caught(ch, k) ? 1 : 0; });
    s.f64("prev_gross", A::prev_gross(ch));
    if (audited) s.f64("max_balance_error", ch.max_balance_error());
  }

  template <class S>
  static void bridge_key(S& s, const BridgeKey<T>& k, bool audited) {
    s.i64("ready", k.ready() ? 1 : 0);
    if (!k.ready()) return;
    s.i64("newton_failures", static_cast<long long>(k.newton_failures()));
    s.i64("caught", A::caught(k) ? 1 : 0);
    s.i64("radiating", A::radiating(k) ? 1 : 0);
    s.part(Part::trailing, [&] {  // the balance's running values, folded after a job whose outputs trail
      s.f64("prev_gross", A::prev_gross(k));
      if (audited) s.f64("max_balance_error", k.max_balance_error());
    });
  }

  template <class S>
  static void string_key(S& s, const StringKey<T>& k, bool audited) {
    s.i64("ready", k.ready() ? 1 : 0);
    if (!k.ready()) return;
    const int n = 2 * k.spec().unison;
    s.i64("newton_failures", static_cast<long long>(k.newton_failures()));
    s.i64("newton_iterations", static_cast<long long>(k.newton_iterations()));
    s.i64("caught", A::caught(k) ? 1 : 0);
    s.f64("prev_gross", A::prev_gross(k));
    s.f64n("c_full", n, [&](int i) { return A::c_full(k, i); });
    s.i64n("outer", n, [&](int i) { return A::outer(k, i); });
    if (audited) s.f64("max_balance_error", k.max_balance_error());
  }

  template <class S>
  static void bridge(S& s, const TwoAxisBridge<T>& b) {
    s.i64("ready", b.ready() ? 1 : 0);
    if (!b.ready()) return;
    s.i64("volume_available", b.volume_velocity_available() ? 1 : 0);
    s.part(Part::trailing, [&] {  // the high-pass's and the radiation's, the trailing unit's
      s.f64("drive.last_energy", b.drive().last_energy());
      s.reals("mic_carry", A::mic_carry(b));
    });
  }

  template <class S>
  static void tail(S& s, const HighBandTail<T>& t, bool audited) {
    s.i64("ready", t.ready() ? 1 : 0);
    if (!t.ready()) return;
    s.part(Part::trailing, [&] {  // the trailing unit steps the network
      s.f64n("out", fdn::kMics, [&](int m) { return t.out(m); });
      if (audited) {
        const FdnAudit& au = t.last_audit();
        s.f64("audit.input", au.input);
        s.f64("audit.coupling", au.coupling);
        s.f64("audit.dissipated", au.dissipated);
        s.f64("audit.gross", au.gross);
      }
    });
  }

  template <class S>
  static void damper(S& s, const DamperDriver<T>& d, int strings) {
    s.i64("dampers", d.dampers());
    s.f64n("engagement", d.dampers(), [&](int k) { return d.engagement(k); });
    s.i64("blocked_strings", d.blocked_strings());
    s.i64("commits", static_cast<long long>(d.commits()));
    s.i64("failed_commits", static_cast<long long>(d.failed_commits()));
    s.f64n("full", strings, [&](int k) { return d.full(k); });
    s.f64n("applied", strings, [&](int k) { return d.applied(k); });
    s.i64n("blocked", strings, [&](int k) { return d.blocked(k) ? 1 : 0; });
  }

  std::vector<ClusterEntry> clusters_;
  std::vector<BankEntry> banks_;
  std::vector<StringEntry> strings_;
  std::vector<const KeyChord<T>*> chords_;
  std::vector<const BridgeKey<T>*> bridge_keys_;
  std::vector<const StringKey<T>*> string_keys_;
  std::vector<BridgeEntry> bridges_;
  std::vector<TailEntry> tails_;
  std::vector<DamperEntry> dampers_;
  std::vector<std::span<const float>> float_outputs_;
  std::vector<std::span<const double>> double_outputs_;
  std::vector<std::span<const double>> audit_outputs_;
  std::vector<std::span<const double>> observed_;
};

// ---- the recorder: a scene's layouts and its fills ------------------------------------------------

/// A record slot's header: word 0 the sample, word 1 the flags. Then the begin part (an audited
/// sample's: T3's energies before the step), then the end part (the plain or audited layout's).
inline constexpr std::size_t kSlotHeader = 2;
inline constexpr std::uint64_t kSlotAudited = 1;  ///< the sample was audited
inline constexpr std::uint64_t kSlotBegun = 2;    ///< begin_sample filled it
inline constexpr std::uint64_t kSlotEnded = 4;    ///< end_sample filled it
inline constexpr std::uint64_t kSlotBad = 8;      ///< a fill met a quantity the layout did not have

/// The layouts of one scene's records and what follows from them alone: a slot's size, the final hashes'.
class RecordLayouts {
 public:
  /// T3's energies before an audited sample's step.
  [[nodiscard]] const Layout& begin_layout() const noexcept { return begin_; }
  /// The states after a sample's step, a plain one's or an audited one's.
  [[nodiscard]] const Layout& end_layout(bool audited) const noexcept { return audited ? audited_ : plain_; }
  /// The final states' layout: a plain sample's.
  [[nodiscard]] const Layout& final_layout() const noexcept { return plain_; }
  /// Words of a record slot (the header, the begin part, the larger end part).
  [[nodiscard]] std::size_t slot_words() const noexcept {
    return kSlotHeader + begin_.words + std::max(plain_.words, audited_.words);
  }
  /// Words of the final hashes (two per quantity of the final layout).
  [[nodiscard]] std::size_t final_words() const noexcept { return 2 * plain_.quantities.size(); }
  /// Whether other layouts are these (the same scene built twice).
  [[nodiscard]] bool same_layouts(const RecordLayouts& o) const noexcept {
    return begin_.same_as(o.begin_) && plain_.same_as(o.plain_) && audited_.same_as(o.audited_);
  }

 protected:
  Layout begin_, plain_, audited_;
};

/// One scene's records: its plan and layouts (built once, allocating) and the fills of a record
/// slot and of the final hashes (never allocating). Every sample's record holds every bank's modes
/// and the groups' snapshots; the final hashes are a plain sample's walk.
template <class T>
class Recorder : public RecordLayouts {
 public:
  explicit Recorder(const Parts<T>& p) : plan_(p) {
    {
      LayoutSink s(begin_);
      plan_.walk_begin(s);
    }
    {
      LayoutSink s(plain_);
      plan_.walk_end(s, false);
    }
    {
      LayoutSink s(audited_);
      plan_.walk_end(s, true);
    }
  }
  Recorder(const Recorder&) = delete;
  Recorder& operator=(const Recorder&) = delete;

  [[nodiscard]] const RecordPlan<T>& plan() const noexcept { return plan_; }

  /// Opens slot for sample k: its header, and on an audited sample T3's energies before the step, those
  /// of `mask`'s parts (none: the header alone).
  void fill_begin(std::span<std::uint64_t> slot, std::int64_t k, bool audited,
                  PartMask mask = kAllParts) const noexcept {
    if (slot.data() == nullptr || slot.size() < slot_words()) return;
    slot[0] = static_cast<std::uint64_t>(k);
    slot[1] = kSlotBegun | (audited ? kSlotAudited : 0);
    if (!audited || mask == 0) return;
    FillSink s(begin_, slot.subspan(kSlotHeader, begin_.words), mask);
    plan_.walk_begin(s);
    if (!s.ok()) slot[1] |= kSlotBad;
  }
  /// Fills slot's end part for sample k (after the step), the quantities of `mask`'s parts; a slot not
  /// opened for k is marked bad.
  void fill_end(std::span<std::uint64_t> slot, std::int64_t k, bool audited,
                PartMask mask = kAllParts) const noexcept {
    if (slot.data() == nullptr || slot.size() < slot_words()) return;
    const std::uint64_t want = kSlotBegun | (audited ? kSlotAudited : 0);
    if (slot[0] != static_cast<std::uint64_t>(k) || (slot[1] & (kSlotBegun | kSlotAudited)) != want)
      slot[1] |= kSlotBad;
    const Layout& l = end_layout(audited);
    FillSink s(l, slot.subspan(kSlotHeader + begin_.words, l.words), mask);
    plan_.walk_end(s, audited);
    slot[1] |= kSlotEnded | (s.ok() ? 0 : kSlotBad);
  }
  /// The final states' hashes (final_words() words: nan1 and raw per quantity). False if the walk
  /// did not match the final layout.
  bool hash_final(std::span<std::uint64_t> out) const noexcept {
    if (out.size() < final_words()) return false;
    HashSink s(plain_, out);
    plan_.walk_end(s, false);
    return s.ok();
  }

 private:
  RecordPlan<T> plan_;
};

// ---- the comparison ------------------------------------------------------------------------------

/// Where two records differ: the sample (-1 for the final states), the part (begin, end or final),
/// the quantity (its index in the part's layout) and the word within it, both words and their kind.
struct Difference {
  std::int64_t sample = -1;
  const char* part = "";
  const Layout* layout = nullptr;
  std::size_t quantity = 0;
  std::size_t index = 0;
  Word word = Word::f64;
  std::uint64_t reference = 0;
  std::uint64_t candidate = 0;
  bool audited = false;
};

/// A run's comparison, kept as it goes (never allocating): what failed, and the NaN payload
/// differences listed apart.
struct Comparison {
  std::int64_t samples = 0;            ///< samples compared
  std::int64_t differing_samples = 0;  ///< samples with a difference beyond NaN bits
  std::int64_t differing_words = 0;
  std::int64_t nan_samples = 0;  ///< samples with NaNs of other bits only (listed apart)
  std::int64_t nan_words = 0;
  std::int64_t structure_errors = 0;   ///< slots that do not line up (sample, audit flag, a bad fill)
  Difference first;                    ///< the first failing difference (differing_words > 0)
  Difference first_nan;                ///< the first NaN payload difference (nan_words > 0)
  std::int64_t structure_sample = -1;  ///< the first structure error's sample
  const char* structure = nullptr;     ///< and what it was

  [[nodiscard]] bool passed() const noexcept { return differing_words == 0 && structure_errors == 0; }
};

/// Compares words [0, l.words) of two records of layout l on bit patterns, those of `mask`'s parts, into
/// c (its counts and its first differences). Returns the failing and the NaN-only words this call found.
inline std::pair<std::int64_t, std::int64_t> compare_words(const Layout& l, const std::uint64_t* ref,
                                                           const std::uint64_t* cand, std::int64_t sample,
                                                           const char* part, bool audited, Comparison& c,
                                                           PartMask mask = kAllParts) noexcept {
  if (l.words == 0) return {0, 0};
  if (mask == kAllParts && std::memcmp(ref, cand, l.words * sizeof(std::uint64_t)) == 0) return {0, 0};
  std::int64_t failing = 0;
  std::int64_t nans = 0;
  for (std::size_t q = 0; q < l.quantities.size(); ++q) {
    const Quantity& qt = l.quantities[q];
    if ((mask & part_bit(qt.part)) == 0 || !qt.compared) continue;
    for (std::size_t i = 0; i < qt.count; ++i) {
      const std::uint64_t a = ref[qt.offset + i];
      const std::uint64_t b = cand[qt.offset + i];
      if (a == b) continue;
      const Difference d{sample, part, &l, q, i, qt.word, a, b, audited};
      if (is_nan(qt.word, a) && is_nan(qt.word, b)) {
        if (c.nan_words++ == 0) c.first_nan = d;
        ++nans;
      } else {
        if (c.differing_words++ == 0) c.first = d;
        ++failing;
      }
    }
  }
  return {failing, nans};
}

/// Compares a candidate's record slot against the reference's for one sample, into c's words, first
/// differences and structure errors: the begin part first (an audited sample's; begin_mask's
/// quantities, 0: none), then the end part (end_mask's), so that the first difference is the sample's
/// first in record order. Returns the failing and the NaN-only words this call found (the samples are
/// the caller's to count: a deferred sample's parts come in two calls).
inline std::pair<std::int64_t, std::int64_t> compare_parts(const RecordLayouts& rec,
                                                           std::span<const std::uint64_t> ref,
                                                           std::span<const std::uint64_t> cand,
                                                           PartMask begin_mask, PartMask end_mask,
                                                           Comparison& c) noexcept {
  const auto structure = [&](const char* what) -> std::pair<std::int64_t, std::int64_t> {
    if (c.structure_errors++ == 0) {
      c.structure = what;
      c.structure_sample = static_cast<std::int64_t>(cand.empty() ? 0 : cand[0]);
    }
    return {0, 0};
  };
  if (ref.size() < rec.slot_words() || cand.size() < rec.slot_words())
    return structure("a slot shorter than its records");
  if ((ref[1] & kSlotBad) != 0) return structure("the reference's record did not match its layout");
  if ((cand[1] & kSlotBad) != 0) return structure("the candidate's record did not match its layout");
  if ((ref[1] & kSlotEnded) == 0 || (cand[1] & kSlotEnded) == 0) return structure("a record not filled");
  if (ref[0] != cand[0]) return structure("the records are of different samples");
  if ((ref[1] & kSlotAudited) != (cand[1] & kSlotAudited))
    return structure("one sample audited, the other plain");
  const bool audited = (ref[1] & kSlotAudited) != 0;
  const auto k = static_cast<std::int64_t>(ref[0]);
  std::int64_t failing = 0;
  std::int64_t nans = 0;
  if (audited && begin_mask != 0) {
    const auto [f, n] = compare_words(rec.begin_layout(), ref.data() + kSlotHeader, cand.data() + kSlotHeader,
                                      k, "begin", audited, c, begin_mask);
    failing += f;
    nans += n;
  }
  const std::size_t end = kSlotHeader + rec.begin_layout().words;
  const auto [f, n] = compare_words(rec.end_layout(audited), ref.data() + end, cand.data() + end, k, "end",
                                    audited, c, end_mask);
  return {failing + f, nans + n};
}

/// One sample's comparison closed in c's counts of samples: it differed (failing words), or only in NaN
/// bits.
inline void count_sample(std::int64_t failing, std::int64_t nans, Comparison& c) noexcept {
  ++c.samples;
  if (failing > 0) ++c.differing_samples;
  if (failing == 0 && nans > 0) ++c.nan_samples;
}

/// compare_parts of every part, and the sample counted: a sample whose records were all filled at its end.
inline void compare_slot(const RecordLayouts& rec, std::span<const std::uint64_t> ref,
                         std::span<const std::uint64_t> cand, Comparison& c) noexcept {
  const auto [failing, nans] = compare_parts(rec, ref, cand, kAllParts, kAllParts, c);
  count_sample(failing, nans, c);
}

/// How a word of kind w reads, for a report: "0x... (value)".
inline std::string word_text(Word w, std::uint64_t bits) {
  char buf[96];
  switch (w) {
    case Word::f64:
      std::snprintf(buf, sizeof buf, "0x%016" PRIx64 " (%.17g)", bits, std::bit_cast<double>(bits));
      break;
    case Word::f32:
      std::snprintf(buf, sizeof buf, "0x%08" PRIx32 " (%.9g)", static_cast<std::uint32_t>(bits),
                    static_cast<double>(std::bit_cast<float>(static_cast<std::uint32_t>(bits))));
      break;
    case Word::i64:
      std::snprintf(buf, sizeof buf, "0x%016" PRIx64 " (%lld)", bits, static_cast<long long>(bits));
      break;
  }
  return buf;
}

/// A difference named in full: "sample 1000 (end, plain) bridge_key0.cluster.contact.force[0]
/// f64: reference 0x0000000000000000 (0), candidate 0x8000000000000000 (-0)".
inline std::string describe(const Difference& d) {
  std::string s;
  if (d.sample >= 0)
    s = "sample " + std::to_string(d.sample) + " (" + d.part + (d.audited ? ", audited) " : ", plain) ");
  else
    s = std::string("the final states (") + d.part + ") ";
  const std::string name = d.layout != nullptr && d.quantity < d.layout->quantities.size()
                               ? d.layout->quantities[d.quantity].name
                               : std::string("?");
  return s + name + "[" + std::to_string(d.index) + "] " + word_name(d.word) + ": reference " +
         word_text(d.word, d.reference) + ", candidate " + word_text(d.word, d.candidate);
}

}  // namespace bdsm::t21
