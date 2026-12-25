// A sub-stepped group at its contract's edges (ADR-0002 6.2-6.6, the damper's step on it, ADR-0002
// Q3; substep.hpp and cluster_substep.hpp): what a client may do between host steps and at a commit,
// each checked against the exact computation it must equal.
//   - A state set directly on a fast string's bank (ModalBank::set_state, clear()) between host
//     steps, without sync_boundaries(): the next step takes it, damped (the idle path's cached sums)
//     and undamped (the predicate's energy), against the explicit fast-rate reference and T3, and no
//     closure is missed after it.
//   - sync_boundaries(): with nothing changed it changes nothing of the step (the K = 1 key stays the
//     host-rate key); after a host's state was set directly it carries the fast modes as a host-rate
//     string's are carried (K = 1 against the host rate), and T3 holds.
//   - Known efforts (external_string_effort on the host or the fast cluster, external_bank_effort on
//     the fast cluster's hammer): every sub-step of the host step, in the slow equation, audited; the
//     K = 1 identity against the host-rate key, T3 and the explicit reference.
//   - A group's fast cluster takes no configuration call while its host holds it (every add_ call,
//     set_string_runs, set_spring_damper, init(), the group's init()); the host's init() releases it,
//     and a former fast cluster runs on its own as a fresh cluster does. Another cluster's
//     add_substep_group, add_substep_string and prepare() refuse a held group, its
//     sync_boundaries() leaves alone a group it does not hold (held by another, or free and
//     initialized again), a host's init() leaves alone a group its failed prepare() gave back and
//     another cluster took, and releases every group it holds after two failed prepare() calls. A key
//     initialized again (StringKey, KeyChord, BridgeKey) after its first arena was freed, zeroed or
//     reset renders as a fresh key: the host's init() reads nothing of its previous arena.
//   - A commit whose hook retunes a sub-stepped string (its modes and K_bb, M_bb alone, a port's psi
//     alone, the last port's too): the group's tables are rebuilt exactly as prepare() builds them;
//     the K = 1 identity, T3 with its parametric work, the explicit reference, a value commit of a
//     retune made outside the hook; a hook that leaves the string unprepared fails the update.
//   - The fused idle pass at P = 1, 2 and 4 interior ports, the dashpot on each port; a group
//     committed to mixed engagement before a scene that needs the predicate's dashpot term; the
//     damper fields of StringKey::invalid_field and the refusals of KeyChord and BridgeKey.
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <memory>
#include <span>
#include <string>
#include <type_traits>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/assemblies/bridge_key.hpp"
#include "bdsm/assemblies/dampers.hpp"
#include "bdsm/assemblies/key_chord.hpp"
#include "bdsm/assemblies/piano_tables.hpp"
#include "bdsm/assemblies/string_key.hpp"
#include "bdsm/junctions/cluster.hpp"
#include "bdsm/resonators/mode_design.hpp"
#include "bdsm/resonators/string_modes.hpp"

#include "spruce_fixture.hpp"
#include "test_util.hpp"

namespace {

constexpr double kFs = 48000.0;

/// The table's damper of `note`, also where the piano has none (F#6 up).
bdsm::DamperKeySpec damper_of(int note) {
  bdsm::DamperKeySpec d = bdsm::default_piano_damper(note);
  d.has_damper = true;
  return d;
}

/// The shape of a rig's strings: P interior ports, the hammer's contact on port hp (-1: no
/// hammer) and the damper's felt on port dp (-1: no damper), at the host rate (K = 0) or sub-stepped.
struct Shape {
  int note = 60;
  int unison = 3;
  int K = 2;
  int P = 3;
  int hp = 0;
  int dp = 2;
  double felt = 0.0;         ///< the felt's position (0: the table's)
  bool old_strings = false;  ///< the first placeholder strings, for a scene found on them
  bool free_board = false;   ///< a heavy free board (1e9 kg, no spring, no loss) instead of the key's
  bool spare = false;        ///< the fast cluster with room for one more of each part, the host for one
                             ///< more group and one more string (refusal tests)
  /// A cluster that adds the group (as its group 0) before the rig's host does (double rigs): the
  /// tests of a second host.
  bdsm::Cluster<double>* pre_host = nullptr;
  /// With pre_host: it also attaches the fast cluster's string 0 (its string 0, on its bank 0's port
  /// 0) while the group is free, before the rig's host adds the group and rebuilds its string list.
  bool pre_string = false;
};

/// StringKey's key built from the Cluster API with every part at hand (the tests set states, give
/// efforts, install hooks and call the fast cluster): a lumped board, a rigid hammer with a felt
/// contact per unison string (hp >= 0), the strings (P interior ports: the hammer's at its strike
/// point, the felt at the damper's position, the others at 0.31, 0.53, 0.71, 0.87 L) at the host
/// rate or sub-stepped, and with a damper a DamperDriver on the host cluster's commit hook. No
/// backcheck.
template <class T>
struct Rig {
  bdsm::StringKeySpec spec;
  Shape sh;
  std::unique_ptr<bdsm::HeapArena> arena;
  bdsm::ModalBank<T> board;
  bdsm::ModalBank<T> hammer;
  bdsm::CBString<T> str[6];
  bdsm::Cluster<T> host;
  bdsm::Cluster<T> fast;
  bdsm::SubstepGroup<T> group;
  bdsm::DamperDriver<T> drv;
  int outer[6] = {-1, -1, -1, -1, -1, -1};
  int con[3] = {-1, -1, -1};
  double c_full[6] = {};
  double pos[4] = {0.31, 0.53, 0.71, 0.87};
  double prev_gross = 0.0;
  typename bdsm::Cluster<T>::Capacity hcap;  ///< the host's capacity (a test builds the host again)

  explicit Rig(const Shape& s) : sh(s) {
    spec = s.old_strings ? bdsmtest::old_piano_key(s.note, kFs) : bdsm::default_piano_key(s.note, kFs);
    spec.unison = s.unison;
    spec.substeps = s.K;
    spec.damper = damper_of(s.note);
    if (s.felt > 0.0) spec.damper.position = s.felt;
    if (s.free_board) {
      spec.board.mass_kg = 1e9;
      spec.board.resistance_kg_s = 1e-9;
      spec.board.stiffness_n_m = 1e-9;
    }
    const int K = s.K;
    const double fsf = K > 0 ? K * kFs : kFs;
    const int ns = 2 * s.unison;
    const bool hammer_on = s.hp >= 0;
    const bool damped = s.dp >= 0;
    int total = 0;
    for (int k = 0; k < ns; ++k) total += bdsm::string_mode_count(polar(k), kFs);
    typename bdsm::Cluster<T>::Capacity hc;
    hc.banks = K > 0 ? 1 : 2;
    hc.strings = ns + (K > 0 && s.spare ? 1 : 0);
    hc.ports = K > 0 ? 0 : 1 + ns;
    hc.junctions = 0;
    hc.contacts = K > 0 ? 0 : s.unison;
    hc.terms = K > 0 ? 0 : 3 * s.unison;
    hc.host_ports = 1;
    hc.substep_groups = K > 0 ? 1 + (s.spare ? 1 : 0) : 0;
    hcap = hc;
    std::size_t bytes = 2 * bdsm::ModalBank<T>::required_bytes(1, 1) + bdsm::Cluster<T>::required_bytes(hc) +
                        bdsm::DamperDriver<T>::required_bytes(ns, 1) + 32 * bdsm::Arena::kAlign;
    for (int k = 0; k < ns; ++k)
      bytes += bdsm::CBString<T>::required_bytes(bdsm::string_mode_count(polar(k), kFs), s.P);
    if (K > 0)
      bytes += bdsm::Cluster<T>::required_bytes(fast_capacity()) +
               bdsm::SubstepGroup<T>::required_bytes(total, K, damped ? total : 0);
    arena = std::make_unique<bdsm::HeapArena>(bytes);
    bdsm::ModeCoeffs bc;
    REQUIRE(board.init(*arena, 1, 1, kFs) == bdsm::Status::ok);
    REQUIRE(bdsm::design_physical_mode(spec.board.mass_kg, spec.board.resistance_kg_s,
                                       spec.board.stiffness_n_m, kFs, bc) == bdsm::Status::ok);
    board.set_mode(0, bc);
    board.set_weight(0, 0, 1.0);
    board.prepare();
    bdsm::ModeCoeffs hmc;
    REQUIRE(hammer.init(*arena, 1, 1, fsf) == bdsm::Status::ok);
    REQUIRE(bdsm::design_rigid_body(spec.hammer.mass_kg, fsf, hmc) == bdsm::Status::ok);
    hammer.set_mode(0, hmc);
    hammer.set_weight(0, 0, 1.0);
    hammer.prepare();
    if (hammer_on) pos[s.hp] = spec.hammer.strike_position;
    if (damped) pos[s.dp] = spec.damper.position;
    for (int k = 0; k < ns; ++k) {
      const bdsm::StringPhysics sp = polar(k);
      REQUIRE(str[k].init(*arena, bdsm::string_mode_count(sp, kFs), s.P, fsf) == bdsm::Status::ok);
      REQUIRE(bdsm::configure_cb_string(str[k], sp,
                                        std::span<const double>(pos, static_cast<std::size_t>(s.P))) ==
              bdsm::Status::ok);
      if (!damped) continue;
      c_full[k] = bdsm::damper_c_for_t60(sp, spec.damper.position, spec.damper.width_m, spec.damper.t60_s);
      REQUIRE(bdsm::configure_damper(str[k], sp, s.dp, spec.damper, c_full[k]) == bdsm::Status::ok);
    }
    REQUIRE(host.init(*arena, hc, kFs) == bdsm::Status::ok);
    REQUIRE(host.add_bank(&board) == 0);
    if (K > 0) {
      REQUIRE(fast.init(*arena, fast_capacity(), fsf) == bdsm::Status::ok);
      REQUIRE(group.init(*arena, &fast, K, total, damped ? total : 0) == bdsm::Status::ok);
    }
    bdsm::Cluster<T>& c = cc();
    const int ph = hammer_on ? c.bank_port(c.add_bank(&hammer), 0) : -1;
    int gi = -1;
    const double wh = std::sqrt(spec.horizontal_admittance_factor);
    const double theta = bdsm::hammer_tilt_rad(spec.hammer.horizontal_fraction);
    for (int i = 0; i < s.unison; ++i) {
      int sv = -1;
      int sh2 = -1;
      if (K > 0) {
        sv = fast.add_string(&str[2 * i]);
        sh2 = fast.add_string(&str[2 * i + 1]);
        if (i == 0) gi = add_group(s);  // after the fast cluster's first strings (pre_string)
        outer[2 * i] = host.add_substep_string(gi, sv, 0, 0, 1.0);
        outer[2 * i + 1] = host.add_substep_string(gi, sh2, 0, 0, wh);
      } else {
        sv = outer[2 * i] = host.add_string(&str[2 * i], 0, 0, 1.0);
        sh2 = outer[2 * i + 1] = host.add_string(&str[2 * i + 1], 0, 0, wh);
      }
      REQUIRE(outer[2 * i] >= 0);
      REQUIRE(outer[2 * i + 1] >= 0);
      if (!hammer_on) continue;
      const bdsm::Term row[3] = {{ph, 1.0},
                                 {c.string_port(sv, s.hp), -std::cos(theta)},
                                 {c.string_port(sh2, s.hp), -std::sin(theta)}};
      con[i] = c.add_contact(row, spec.hammer.felt_law());
      REQUIRE(con[i] >= 0);
    }
    if (damped) {
      REQUIRE(drv.init(*arena, host, ns, 1) == bdsm::Status::ok);
      for (int k = 0; k < ns; ++k)
        REQUIRE(drv.add_string(0, outer[k], &str[k], c_full[k]) == bdsm::Status::ok);
      drv.attach();
    }
    REQUIRE(host.prepare() == bdsm::Status::ok);
    if (hammer_on)
      for (int i = 0; i < s.unison; ++i) c.set_contact_compression(con[i], -spec.hammer.catch_distance_m);
  }

  [[nodiscard]] bdsm::StringPhysics polar(int k) const {
    return bdsm::StringKey<T>::polarized(spec, k / 2, k % 2);
  }
  /// The group added to the host (its index there), after the pre_host's calls (Shape::pre_host).
  int add_group(const Shape& s) {
    if constexpr (std::is_same_v<T, double>)
      if (s.pre_host != nullptr) {
        REQUIRE(s.pre_host->add_substep_group(&group) == 0);
        if (s.pre_string) REQUIRE(s.pre_host->add_substep_string(0, 0, 0, 0) == 0);
      }
    return host.add_substep_group(&group);
  }
  [[nodiscard]] typename bdsm::Cluster<T>::Capacity fast_capacity() const {
    const int x = sh.spare ? 1 : 0;
    typename bdsm::Cluster<T>::Capacity fc;
    fc.banks = 1 + x;
    fc.strings = 2 * sh.unison + x;
    fc.ports = 1 + 2 * sh.unison + 2 * x;
    fc.junctions = x;
    fc.contacts = sh.unison + x;
    fc.terms = 3 * sh.unison + 4 * x;
    fc.host_ports = 0;
    fc.substep_groups = x;
    return fc;
  }
  [[nodiscard]] int strings() const { return 2 * sh.unison; }
  /// The cluster of the hammer and the contacts, the hammer's bank there and string k's index there.
  bdsm::Cluster<T>& cc() { return sh.K > 0 ? fast : host; }
  [[nodiscard]] int hammer_bank() const { return sh.K > 0 ? 0 : 1; }
  [[nodiscard]] int cc_string(int k) const { return sh.K > 0 ? k : outer[k]; }

  /// Replace the driver's commit hook with one that sets each committed string's dashpot to
  /// target[k] (string k of the rig: per-string commits the one damper cannot make).
  double target[6] = {};
  void use_targets() {
    for (int k = 0; k < strings(); ++k) target[k] = str[k].dashpot();
    host.set_string_commit_hook(&Rig::commit, this);
  }
  static void commit(void* ctx, int s) noexcept BDSM_NONBLOCKING {
    auto* self = static_cast<Rig*>(ctx);
    for (int k = 0; k < self->strings(); ++k)
      if (self->outer[k] == s) (void)self->str[k].set_dashpot(self->target[k]);
  }

  /// StringKey::strike: the nearest string two host samples of travel above the hammer.
  void strike(double speed) {
    const double gap = 2.0 * speed / kFs;
    double dmax = -1e300;
    for (int i = 0; i < sh.unison; ++i) dmax = std::max(dmax, cc().contact_state(con[i]).compression);
    for (int i = 0; i < sh.unison; ++i)
      cc().set_contact_compression(con[i], cc().contact_state(con[i]).compression - dmax - gap);
    hammer.set_state(0, 0.0, speed);
  }

  /// One host step; with Audit its balance error (StringKey::process's measure).
  template <bool Audit>
  double step() {
    double e0 = 0.0;
    if constexpr (Audit) e0 = host.energy();
    host.template step<Audit>();
    if constexpr (Audit) {
      const double e1 = host.energy();
      const bdsm::ClusterAudit& au = host.last_audit();
      const double err = (e1 - e0) - (au.ext_work - au.dissipated + au.parametric_work);
      const double den =
          std::max({e0, e1, std::fabs(au.ext_work) + au.dissipated, au.gross_work, prev_gross, 1e-30});
      prev_gross = au.gross_work;
      return std::fabs(err) / den;
    }
    return 0.0;
  }

  /// Every state the step moves: the strings' modes (and sub-stepped, their host-rate records and
  /// held flows), the board, the hammer and the contacts' compressions.
  [[nodiscard]] std::vector<double> snapshot() {
    std::vector<double> x;
    for (int k = 0; k < strings(); ++k) {
      const bdsm::ModalBank<T>& b = str[k].bank();
      for (int n = 0; n < b.modes(); ++n) {
        x.push_back(b.position(n));
        x.push_back(b.velocity(n));
      }
    }
    if (sh.K > 0)
      for (int k = 0; k < group.strings(); ++k) {
        x.push_back(group.string(k).slow.u_b);
        x.push_back(group.string(k).slow.v_b);
        x.push_back(group.string(k).vhat);
      }
    x.push_back(board.position(0));
    x.push_back(board.velocity(0));
    x.push_back(hammer.position(0));
    x.push_back(hammer.velocity(0));
    for (int i = 0; i < sh.unison && sh.hp >= 0; ++i) x.push_back(cc().contact_state(con[i]).compression);
    return x;
  }
};

template <class T>
std::unique_ptr<Rig<T>> make_rig(const Shape& s) {
  return std::make_unique<Rig<T>>(s);
}

bool same(const std::vector<double>& a, const std::vector<double>& b) {
  return a.size() == b.size() && std::memcmp(a.data(), b.data(), a.size() * sizeof(double)) == 0;
}

/// Every field of a step's audit, for twins compared bit for bit.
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

/// Key a against key r (the explicit fast-rate reference, or the host-rate key) in lockstep: the
/// largest difference of the board's velocity, of the strings' energy-weighted states (sqrt(k) q,
/// sqrt(m) v; only between two sub-stepped keys, whose modes share their frame) and of the contacts'
/// compressions, each over the run's peak of r's.
struct Agreement {
  double pb = 0.0, db = 0.0;  // the board
  double px = 0.0, dx = 0.0;  // the strings' states
  double pd = 0.0, dd = 0.0;  // the compressions
  void add(Rig<double>& a, Rig<double>& r, bool states) {
    const double vb = a.board.flow_end(0);
    const double vr = r.board.flow_end(0);
    pb = std::max(pb, std::fabs(vr));
    db = std::max(db, std::fabs(vb - vr));
    for (int i = 0; i < a.sh.unison && a.sh.hp >= 0; ++i) {
      const double d = a.cc().contact_state(a.con[i]).compression;
      const double d2 = r.cc().contact_state(r.con[i]).compression;
      pd = std::max(pd, std::fabs(d2));
      dd = std::max(dd, std::fabs(d - d2));
    }
    if (!states) return;
    for (int k = 0; k < a.strings(); ++k) {
      const bdsm::ModalBank<double>& ba = a.str[k].bank();
      const bdsm::ModalBank<double>& br = r.str[k].bank();
      for (int n = 0; n < ba.modes(); ++n) {
        const double sk = std::sqrt(ba.stiffness(n));
        const double sm = std::sqrt(ba.mass(n));
        px = std::max({px, std::fabs(br.position(n)) * sk, std::fabs(br.velocity(n)) * sm});
        dx = std::max({dx, std::fabs(ba.position(n) - br.position(n)) * sk,
                       std::fabs(ba.velocity(n) - br.velocity(n)) * sm});
      }
    }
  }
  [[nodiscard]] double board() const { return pb > 0.0 ? db / pb : db; }
  [[nodiscard]] double state() const { return px > 0.0 ? dx / px : dx; }
  [[nodiscard]] double gap() const { return pd > 0.0 ? dd / pd : dd; }
};

}  // namespace

// ------------------------------------------------------------------ a state set directly

// A fast string's modes set directly between host steps (ModalBank::set_state on one mode, or clear()
// of the bank: a silenced string), with no sync_boundaries(): the next step takes the state as it
// now is. Damped (dampers down: the idle path's next sums were cached by the last idle commit) and
// undamped (A6's per-mode path), in lockstep with the explicit fast-rate reference (every step K
// explicit sub-steps from the bank's state), the same change made to both: G2, C4, F6; K = 2 and 4;
// unison 3; the strike at 40, the dampers down from 600, the change at 1200 (ringing, idle). The
// default agrees with the reference to rounding, T3 holds at every step after the change, and the
// change mattered (the states differ from a twin without it). Before the group took the bank's
// edit count, the damped default stepped the cached sums of the state before the change: the
// board 4.5e-3 (G2), 4.7e-3 (C4) and 6.1e-4 (F6) of its peak from the reference after a set_state,
// 2.6e-2, 8.8e-2 and 0.20 after a clear(), and T3 up to 2.6e-5.
TEST_CASE("Sub-stepping contract: a fast bank's state set directly is the next step's state",
          "[substep][contract][direct]") {
  double worst_board = 0.0;
  double worst_state = 0.0;
  double worst_balance = 0.0;
  int configs = 0;
  for (const bool damped : {true, false}) {
    for (const int note : {43, 60, 89}) {
      for (const int K : {2, 4}) {
        for (const int how : {0, 1}) {  // set_state of one mode, clear() of the bank
          Shape s;
          s.note = note;
          s.K = K;
          s.dp = damped ? 2 : -1;
          auto a = make_rig<double>(s);
          auto r = make_rig<double>(s);
          auto u = make_rig<double>(s);  // no change: the change matters
          r->group.set_explicit_reference(true);
          Agreement ag;
          double balance = 0.0;
          bool differs = false;
          for (int n = 0; n < 2400; ++n) {
            for (Rig<double>* x : {a.get(), r.get(), u.get()}) {
              if (n == 40) {
                if (damped) REQUIRE(x->drv.lift_now(0) == bdsm::Status::ok);
                x->strike(4.0);
              }
              if (damped && n == 600) (void)x->drv.set_engagement(0, 1.0);
              if (n == 1200 && x != u.get()) {
                bdsm::ModalBank<double>& b = x->str[2].bank();
                if (how == 0)
                  b.set_state(2, 2.0 * b.position(2), -b.velocity(2) + 1e-3);
                else
                  b.clear();
              }
            }
            const double e = a->step<true>();
            (void)r->step<false>();
            (void)u->step<false>();
            if (n >= 1200) {
              balance = std::max(balance, e);
              ag.add(*a, *r, true);
              differs = differs || !same(a->snapshot(), u->snapshot());
            }
          }
          INFO((damped ? "damped" : "undamped")
               << " note " << note << " K " << K << (how == 0 ? " set_state" : " clear()") << ": board "
               << ag.board() << ", states " << ag.state() << ", compressions " << ag.gap() << ", balance "
               << balance);
          CHECK(ag.board() <= 1e-11);
          CHECK(ag.state() <= 1e-11);
          CHECK(balance < 1e-11);
          CHECK(differs);
          CHECK(a->host.newton_failures() == 0);
          CHECK(a->group.idle_steps() > 1000);
          worst_board = std::max(worst_board, ag.board());
          worst_state = std::max(worst_state, ag.state());
          worst_balance = std::max(worst_balance, balance);
          ++configs;
        }
      }
    }
  }
  INFO(configs << " configurations: worst board " << worst_board << ", states " << worst_state << ", balance "
               << worst_balance);
  CHECK(configs == 24);
}

// The predicate's energy (SubstepString::e_rel) after a direct change: a hammer resting 1e-9 m below
// strings at rest (e_rel = 0), then string 0's first mode given a velocity toward the hammer with no
// sync. The "can close" bound must use the string's energy after the change, or an idle step ends
// with the contact closed: the felt's potential stored with no work booked. C4 and C7, damped and
// not, K = 2. No idle step ends closed, and the run agrees with the explicit reference. Before the
// group took the bank's edit count, each scene ended one idle step closed (a missed closure;
// pre-existing in A6: e_rel was refreshed only by sync_boundaries()), T3 up to 2.4e-8.
TEST_CASE("Sub-stepping contract: no closure is missed after a state set directly",
          "[substep][contract][direct][predicate]") {
  int scenes = 0;
  for (const bool damped : {true, false}) {
    for (const int note : {60, 96}) {
      for (const double v0 : {-1e-2, -1e-1}) {
        Shape s;
        s.note = note;
        s.unison = 1;
        s.dp = damped ? 2 : -1;
        auto a = make_rig<double>(s);
        auto r = make_rig<double>(s);
        r->group.set_explicit_reference(true);
        for (Rig<double>* x : {a.get(), r.get()}) {
          x->cc().set_contact_compression(x->con[0], -1e-9);
          x->hammer.set_state(0, x->hammer.position(0), 0.0);
        }
        Agreement ag;
        int missed = 0;
        double balance = 0.0;
        for (int n = 0; n < 60; ++n) {
          if (n == 10)
            for (Rig<double>* x : {a.get(), r.get()}) x->str[0].bank().set_state(0, 0.0, v0);
          balance = std::max(balance, a->step<true>());
          (void)r->step<false>();
          ag.add(*a, *r, true);
          if (!a->group.last_active() && a->cc().contact_state(a->con[0]).compression > 0.0) ++missed;
        }
        INFO((damped ? "damped" : "undamped")
             << " note " << note << " v0 " << v0 << ": " << missed << " idle steps ended closed; board "
             << ag.board() << ", gap " << ag.gap() << ", balance " << balance);
        CHECK(missed == 0);
        CHECK(ag.board() <= 1e-11);
        CHECK(ag.gap() <= 1e-11);
        CHECK(balance < 1e-11);
        CHECK(a->group.active_steps() > 0);
        ++scenes;
      }
    }
  }
  CHECK(scenes == 8);
}

// ------------------------------------------------------------------ sync_boundaries()

// sync_boundaries() with nothing changed: the K = 1 key stays ADR-0001's host-rate key (both synced at
// the same step, in contact and while ringing; damped and undamped; G2, C4, C7 (undamped), unison 1
// and 3), and a K = 2 key keeps its held flows, its energy and its cached sums through the call.
// Before the carry, the sync set the fast side's held flow to the boundary's end velocity without
// moving the modes, a change of H_s no audit booked: the K = 1 key left the host-rate key by 7.3e-5
// to 7.6e-5 (G2), 5.4e-5 to 2.1e-4 (C4) and 1.5e-4 (C7) of the board's peak.
TEST_CASE("Sub-stepping contract: sync_boundaries() with nothing changed changes nothing",
          "[substep][contract][sync]") {
  double worst = 0.0;
  for (const bool damped : {true, false}) {
    for (const int note : {43, 60, 96}) {
      if (damped && note == 96) continue;
      for (const int unison : {1, 3}) {
        Shape s;
        s.note = note;
        s.unison = unison;
        s.dp = damped ? 2 : -1;
        Shape s0 = s;
        s0.K = 0;
        s.K = 1;
        auto h = make_rig<double>(s0);
        auto o = make_rig<double>(s);
        Agreement before;
        Agreement after;
        for (int n = 0; n < 2000; ++n) {
          for (Rig<double>* x : {h.get(), o.get()}) {
            if (n == 20) {
              if (damped) REQUIRE(x->drv.lift_now(0) == bdsm::Status::ok);
              x->strike(4.0);
            }
            if (n == 23 || n == 1000) x->host.sync_boundaries();  // in contact, and ringing
          }
          (void)h->step<false>();
          (void)o->step<false>();
          (n < 23 ? before : after).add(*o, *h, false);
        }
        INFO((damped ? "damped" : "undamped")
             << " note " << note << " unison " << unison << ": K = 1 against the host rate, before the syncs "
             << before.board() << ", after " << after.board() << " of the board's peak");
        CHECK(after.board() <= 1e-11);  // rounding, gathered over 2,000 steps: 1.2e-12 at worst
        worst = std::max(worst, after.board());
      }
    }
  }
  INFO("worst " << worst);
  // A sub-stepped key's held flows, energy and cached sums through the call (K = 2, dampers down,
  // ringing: the idle path caches its next sums).
  Shape s;
  s.K = 2;
  auto r = make_rig<double>(s);
  REQUIRE(r->drv.lift_now(0) == bdsm::Status::ok);
  r->strike(4.0);
  for (int n = 0; n < 600; ++n) r->step<false>();
  (void)r->drv.set_engagement(0, 1.0);
  for (int n = 0; n < 200; ++n) r->step<false>();
  REQUIRE_FALSE(r->group.last_active());
  std::vector<bdsm::SubstepString<double>> held;
  for (int k = 0; k < r->strings(); ++k) held.push_back(r->group.string(k));
  r->host.sync_boundaries();
  for (int k = 0; k < r->strings(); ++k) {
    const bdsm::SubstepString<double>& st = r->group.string(k);
    CHECK(st.vhat == held[static_cast<std::size_t>(k)].vhat);
    CHECK(st.vhat_prev == held[static_cast<std::size_t>(k)].vhat_prev);
    CHECK(st.e_rel == held[static_cast<std::size_t>(k)].e_rel);
    CHECK(st.cached);
    CHECK(st.slow.v_b == held[static_cast<std::size_t>(k)].slow.v_b);
    CHECK(r->str[k].v_b() == st.vhat);  // the fast string's own record: held at vhat
  }
}

// sync_boundaries() after a host's state was set directly (the board's velocity and displacement
// moved: ModalBank::set_state on the host), on a ringing key: a host-rate string keeps its modes'
// relative state and its boundary snaps to the host (its modes are carried with it); the sub-stepped
// string's fast side follows the change of its record's v_b, so the K = 1 key stays the host-rate
// key, and T3 holds from the first step after the change on (K = 1, 2, 4). Damped and undamped, C4
// and G2, unison 3. Before the carry the fast side's held flow was set to the boundary's velocity and
// the modes were not carried: the K = 1 key departed at the change, by 2.1e-4 (G2) and 9.2e-6 (C4) of
// the board's peak.
TEST_CASE("Sub-stepping contract: sync_boundaries() after a host moved directly carries the fast modes",
          "[substep][contract][sync]") {
  for (const bool damped : {true, false}) {
    for (const int note : {43, 60}) {
      Shape s;
      s.note = note;
      s.dp = damped ? 2 : -1;
      Shape s0 = s;
      s0.K = 0;
      s.K = 1;
      auto h = make_rig<double>(s0);
      auto o = make_rig<double>(s);
      Agreement after;
      for (int n = 0; n < 1600; ++n) {
        for (Rig<double>* x : {h.get(), o.get()}) {
          if (n == 20) {
            if (damped) REQUIRE(x->drv.lift_now(0) == bdsm::Status::ok);
            x->strike(4.0);
          }
          if (n == 800) {
            x->board.set_state(0, x->board.position(0) + 2e-7, x->board.velocity(0) - 3e-4);
            x->host.sync_boundaries();
          }
        }
        (void)h->step<false>();
        (void)o->step<false>();
        if (n >= 800) after.add(*o, *h, false);
      }
      INFO((damped ? "damped" : "undamped")
           << " note " << note << ": K = 1 against the host rate after the change " << after.board()
           << " of the board's peak");
      CHECK(after.board() <= 1e-12);
      for (const int K : {1, 2, 4}) {
        s.K = K;
        auto k = make_rig<double>(s);
        double balance = 0.0;
        for (int n = 0; n < 1200; ++n) {
          if (n == 20) {
            if (damped) REQUIRE(k->drv.lift_now(0) == bdsm::Status::ok);
            k->strike(4.0);
          }
          if (n == 600 || n == 25) {  // ringing, and in contact
            k->board.set_state(0, k->board.position(0) + 2e-7, k->board.velocity(0) - 3e-4);
            k->host.sync_boundaries();
          }
          balance = std::max(balance, k->step<true>());
        }
        INFO("K " << K << ": balance " << balance);
        CHECK(balance < 1e-11);
        CHECK(k->host.newton_failures() == 0);
      }
    }
  }
}

// ------------------------------------------------------------------ known efforts

namespace {

/// The efforts of the scene: a pulse on string 0's pickup port (port 1) in contact and after it, a
/// sustained sinusoid on string 1's hammer port (port 0) given to the cluster of the contacts (the
/// fast cluster of a sub-stepped key), a pulse on the damper's port of string 0 (damped keys), and
/// a push of the hammer during the contact (its bank on the cluster of the contacts).
template <class T>
void give_efforts(Rig<T>& x, int n, bool through_fast) {
  if ((n >= 42 && n < 46) || (n >= 300 && n < 305))
    x.host.external_string_effort(x.outer[0], 1, 0.05 * (n % 3 == 0 ? -1.0 : 1.0));
  if (n >= 400 && n < 500) {
    const double e = 0.02 * std::sin(2.0 * bdsmtest::kPi * 700.0 * n / kFs);
    if (through_fast)
      x.cc().external_string_effort(x.cc_string(1), 0, e);
    else
      x.host.external_string_effort(x.outer[1], 0, e);
  }
  if (x.sh.dp >= 0 && n >= 600 && n < 603) x.host.external_string_effort(x.outer[0], x.sh.dp, 0.03);
  if (n >= 43 && n < 47) x.cc().external_bank_effort(x.hammer_bank(), 0, -2.0);
}

}  // namespace

// A known effort on a sub-stepped string (external_string_effort, through the host's index or on the
// fast cluster) acts in every sub-step of the next host step, as on a host-rate string over its step:
// the K = 1 key with the same efforts is the host-rate key (G2, C4, F6; unison 1 and 3; damped and
// not; a strike at 40, efforts in contact and while ringing, a push of the hammer through the fast
// cluster), within 1e-12 of the board's peak. Before, the host dropped an effort on a sub-stepped
// string (its group never read it) and the fast cluster applied its own in one sub-step of the next
// run, out of the slow equation and the audit: the K = 1 key departed at the first effort, by 2.6e-3
// to 9.0e-3 of the board's peak.
TEST_CASE("Sub-stepping contract: known efforts on a sub-stepped key are the host-rate key's at K = 1",
          "[substep][contract][efforts]") {
  double worst = 0.0;
  for (const bool damped : {true, false}) {
    for (const int note : {43, 60, 89}) {
      for (const int unison : {1, 3}) {
        Shape s;
        s.note = note;
        s.unison = unison;
        s.dp = damped ? 2 : -1;
        Shape s0 = s;
        s0.K = 0;
        s.K = 1;
        auto h = make_rig<double>(s0);
        auto o = make_rig<double>(s);
        Agreement ag;
        for (int n = 0; n < 1200; ++n) {
          for (Rig<double>* x : {h.get(), o.get()}) {
            if (n == 40) {
              if (damped) REQUIRE(x->drv.lift_now(0) == bdsm::Status::ok);
              x->strike(4.0);
            }
            give_efforts(*x, n, true);
          }
          (void)h->step<false>();
          (void)o->step<false>();
          ag.add(*o, *h, false);
        }
        INFO((damped ? "damped" : "undamped")
             << " note " << note << " unison " << unison << ": K = 1 against the host rate " << ag.board()
             << " of the board's peak, compressions " << ag.gap());
        CHECK(ag.board() <= 1e-12);
        CHECK(ag.gap() <= 1e-12);
        CHECK(o->host.newton_failures() == 0);
        worst = std::max(worst, ag.board());
      }
    }
  }
  INFO("worst " << worst);
  CHECK(worst > 0.0);
}

// The same efforts at K = 2 and 4: the group runs its fast side at every step with an effort (the
// idle map takes none), T3 holds with the efforts' work booked (ext_work: the runs' and the
// superposition's), the explicit reference agrees, and an effort given through the host and one
// given to the fast cluster are the same effort, bit for bit. Before, no step ran for an effort, T3
// reached 1.1e-3 (G2) and the reference 5.7e-4 of the board's peak.
TEST_CASE("Sub-stepping contract: known efforts are audited and agree with explicit sub-steps",
          "[substep][contract][efforts]") {
  double worst_balance = 0.0;
  for (const bool damped : {true, false}) {
    for (const int note : {43, 60, 89}) {
      for (const int K : {2, 4}) {
        Shape s;
        s.note = note;
        s.K = K;
        s.dp = damped ? 2 : -1;
        auto a = make_rig<double>(s);
        auto r = make_rig<double>(s);
        auto f = make_rig<double>(s);  // the string efforts through the host only
        r->group.set_explicit_reference(true);
        Agreement ag;
        double balance = 0.0;
        double ext = 0.0;
        int forced = 0;
        int differ = 0;
        for (int n = 0; n < 1200; ++n) {
          for (Rig<double>* x : {a.get(), r.get(), f.get()}) {
            if (n == 40) {
              if (damped) REQUIRE(x->drv.lift_now(0) == bdsm::Status::ok);
              x->strike(4.0);
            }
            give_efforts(*x, n, x != f.get());
          }
          const bool effort = n >= 400 && n < 500;
          balance = std::max(balance, a->step<true>());
          ext += std::fabs(a->host.last_audit().ext_work);
          (void)r->step<false>();
          (void)f->step<true>();
          ag.add(*a, *r, true);
          forced += effort && a->group.last_active() ? 1 : 0;
          differ += same(a->snapshot(), f->snapshot()) &&
                            same(audit_of(a->host.last_audit()), audit_of(f->host.last_audit()))
                        ? 0
                        : 1;
        }
        INFO((damped ? "damped" : "undamped")
             << " note " << note << " K " << K << ": balance " << balance << ", reference board "
             << ag.board() << " states " << ag.state() << " gap " << ag.gap() << "; " << forced
             << " steps ran for an effort, " << differ << " steps differ between the entry points");
        CHECK(balance < 1e-11);
        CHECK(ext > 0.0);
        CHECK(ag.board() <= 1e-11);
        CHECK(ag.state() <= 1e-11);
        CHECK(ag.gap() <= 1e-11);
        CHECK(forced == 100);
        CHECK(differ == 0);
        CHECK(a->host.newton_failures() == 0);
        worst_balance = std::max(worst_balance, balance);
      }
    }
  }
  INFO("worst balance " << worst_balance);
}

// ------------------------------------------------------------------ the fast cluster is its host's

// A group's fast cluster takes no configuration call while its host holds it: every add_ call (a
// bank, a string, ports, junctions, a contact, a group) returns -1, set_string_runs and
// set_spring_damper invalid_argument, and the fast cluster stays prepared; so do prepare() and the
// update service (test_substep_dampers). The fast cluster has room for one more of each part, so
// each call would have succeeded but for its refusal. Twins over 600 audited steps (the calls at step
// 93, in contact; G2 and C4, K = 2 and 4): the twin that made them is the other's bit for bit, and T3
// holds.
// Before, each left the fast cluster unprepared while the host kept stepping the group: its runs did
// nothing while the idle map ran, every step after differed and T3 reached 9.6e-8 to 3.3e-5.
TEST_CASE("Sub-stepping contract: a group's fast cluster refuses its configuration calls",
          "[substep][contract][owned]") {
  for (const int note : {43, 60}) {
    for (const int K : {2, 4}) {
      Shape s;
      s.note = note;
      s.K = K;
      s.spare = true;
      auto x = make_rig<double>(s);
      auto y = make_rig<double>(s);
      // Parts for the calls: a bank and a string, initialized.
      bdsm::HeapArena extra(bdsm::ModalBank<double>::required_bytes(1, 1) +
                            bdsm::CBString<double>::required_bytes(4, 2) + 4 * bdsm::Arena::kAlign);
      bdsm::ModalBank<double> bank;
      bdsm::CBString<double> str;
      REQUIRE(bank.init(extra, 1, 1, K * kFs) == bdsm::Status::ok);
      REQUIRE(str.init(extra, 4, 2, K * kFs) == bdsm::Status::ok);
      int differ = 0;
      double balance = 0.0;
      for (int n = 0; n < 600; ++n) {
        if (n == 90) {
          x->strike(4.0);
          y->strike(4.0);
        }
        if (n == 93) {
          bdsm::Cluster<double>& f = x->fast;
          const bdsm::Term row[2] = {{0, 1.0}, {1, -1.0}};
          CHECK(f.add_bank(&bank) == -1);
          CHECK(f.add_string(&str) == -1);
          CHECK(f.bank_port(0, 0) == -1);
          CHECK(f.string_port(0, 0) == -1);
          CHECK(f.add_rigid(row) == -1);
          CHECK(f.add_spring_damper(row, 1e3, 1.0) == -1);
          CHECK(f.add_contact(row, x->spec.hammer.felt_law()) == -1);
          CHECK(f.add_substep_group(&x->group) == -1);
          CHECK(f.add_substep_string(0, 0, 0, 0) == -1);
          CHECK(f.set_spring_damper(0, 1e3, 1.0) == bdsm::Status::invalid_argument);
          CHECK(f.set_string_runs(true) == bdsm::Status::invalid_argument);
          CHECK(f.set_string_runs(false) == bdsm::Status::invalid_argument);
          CHECK(f.prepare() == bdsm::Status::invalid_argument);
          CHECK(f.prepared());
          CHECK(f.owned_by_host());
        }
        balance = std::max(balance, x->step<true>());
        (void)y->step<true>();
        differ += same(x->snapshot(), y->snapshot()) &&
                          same(audit_of(x->host.last_audit()), audit_of(y->host.last_audit()))
                      ? 0
                      : 1;
      }
      INFO("note " << note << " K " << K << ": " << differ << " steps differ, balance " << balance);
      CHECK(differ == 0);
      CHECK(balance < 1e-11);
      CHECK(x->group.active_steps() > 20);
    }
  }
}

// init(): on a group's fast cluster, and on the group, while the host holds them, invalid_argument,
// changing nothing (the host keeps stepping them, bit for bit as a twin's); the host's init()
// releases both, and from then the former fast cluster's init() runs: rebuilt on its own as a
// host-rate damped key (a board, a hammer, two damped strings, a contact), it runs bit for bit as the
// same key on a fresh Cluster, struck and with T3, and its update service takes commits. Before, the
// fast cluster's init() re-carved it while the host kept stepping its group on the old contact count
// (out of range of the new storage: 207 of 300 steps differed here), and a held group's init() let
// the host step it on a cleared table.
TEST_CASE("Sub-stepping contract: the host's init() releases its fast cluster, which then runs on its own",
          "[substep][contract][owned]") {
  Shape s;
  s.K = 2;
  auto x = make_rig<double>(s);
  auto y = make_rig<double>(s);
  bdsm::HeapArena spare(std::size_t{1} << 22);
  int differ = 0;
  for (int n = 0; n < 300; ++n) {
    if (n == 90) {
      x->strike(4.0);
      y->strike(4.0);
    }
    if (n == 93) {
      CHECK(x->fast.init(spare, x->fast_capacity(), 2 * kFs) == bdsm::Status::invalid_argument);
      CHECK(spare.used() == 0);
      CHECK(x->fast.initialized());
      CHECK(x->fast.prepared());
      CHECK(x->group.init(spare, &x->fast, 2, 10) == bdsm::Status::invalid_argument);
      CHECK(spare.used() == 0);
      CHECK(x->group.initialized());
    }
    x->step<false>();
    y->step<false>();
    differ += same(x->snapshot(), y->snapshot()) ? 0 : 1;
  }
  CHECK(differ == 0);
  // The host's init() releases them.
  typename bdsm::Cluster<double>::Capacity hc;
  hc.banks = 1;
  hc.strings = 1;
  hc.ports = 0;
  hc.junctions = 0;
  hc.contacts = 0;
  hc.terms = 0;
  hc.host_ports = 1;
  REQUIRE(x->host.init(spare, hc, kFs) == bdsm::Status::ok);
  CHECK_FALSE(x->fast.owned_by_host());
  CHECK(x->group.init(spare, &x->fast, 2, 10) == bdsm::Status::ok);
  // The former fast cluster on its own, beside a fresh cluster built alike.
  auto build = [](bdsm::Cluster<double>& c, bdsm::Arena& arena, bdsm::ModalBank<double>& board,
                  bdsm::ModalBank<double>& ham, bdsm::CBString<double>* sp, bdsm::DamperDriver<double>& drv) {
    const bdsm::StringKeySpec ks = bdsm::default_piano_key(60, kFs);
    const bdsm::DamperKeySpec dk = damper_of(60);
    bdsm::ModeCoeffs mc;
    REQUIRE(board.init(arena, 1, 1, kFs) == bdsm::Status::ok);
    REQUIRE(bdsm::design_physical_mode(ks.board.mass_kg, ks.board.resistance_kg_s, ks.board.stiffness_n_m,
                                       kFs, mc) == bdsm::Status::ok);
    board.set_mode(0, mc);
    board.set_weight(0, 0, 1.0);
    board.prepare();
    REQUIRE(ham.init(arena, 1, 1, kFs) == bdsm::Status::ok);
    REQUIRE(bdsm::design_rigid_body(ks.hammer.mass_kg, kFs, mc) == bdsm::Status::ok);
    ham.set_mode(0, mc);
    ham.set_weight(0, 0, 1.0);
    ham.prepare();
    typename bdsm::Cluster<double>::Capacity cap;
    cap.banks = 2;
    cap.strings = 2;
    cap.ports = 3;
    cap.junctions = 0;
    cap.contacts = 1;
    cap.terms = 3;
    cap.host_ports = 1;
    REQUIRE(c.init(arena, cap, kFs) == bdsm::Status::ok);
    REQUIRE(c.add_bank(&board) == 0);
    const int ph = c.bank_port(c.add_bank(&ham), 0);
    const double pos[3] = {ks.hammer.strike_position, ks.pickup_position, dk.position};
    int sport[2] = {-1, -1};
    REQUIRE(drv.init(arena, c, 2, 1) == bdsm::Status::ok);
    for (int k = 0; k < 2; ++k) {
      const bdsm::StringPhysics phys = bdsm::StringKey<double>::polarized(ks, 0, k);
      REQUIRE(sp[k].init(arena, bdsm::string_mode_count(phys, kFs), 3, kFs) == bdsm::Status::ok);
      REQUIRE(bdsm::configure_cb_string(sp[k], phys, std::span<const double>(pos, 3)) == bdsm::Status::ok);
      const double cf = bdsm::damper_c_for_t60(phys, dk.position, dk.width_m, dk.t60_s);
      REQUIRE(bdsm::configure_damper(sp[k], phys, 2, dk, cf) == bdsm::Status::ok);
      const int si = c.add_string(&sp[k], 0, 0, k == 0 ? 1.0 : std::sqrt(ks.horizontal_admittance_factor));
      REQUIRE(si == k);
      sport[k] = c.string_port(si, 0);
      REQUIRE(drv.add_string(0, si, &sp[k], cf) == bdsm::Status::ok);
    }
    drv.attach();
    const double theta = bdsm::hammer_tilt_rad(ks.hammer.horizontal_fraction);
    const bdsm::Term row[3] = {{ph, 1.0}, {sport[0], -std::cos(theta)}, {sport[1], -std::sin(theta)}};
    REQUIRE(c.add_contact(row, ks.hammer.felt_law()) == 0);
    REQUIRE(c.prepare() == bdsm::Status::ok);
    c.set_contact_compression(0, -1e-3);
    ham.set_state(0, 0.0, 3.0);
  };
  bdsm::HeapArena ra(std::size_t{1} << 22);
  bdsm::HeapArena rb(std::size_t{1} << 22);
  bdsm::ModalBank<double> board_a, board_b, ham_a, ham_b;
  bdsm::CBString<double> str_a[2], str_b[2];
  bdsm::DamperDriver<double> drv_a, drv_b;
  bdsm::Cluster<double> fresh;
  build(x->fast, ra, board_a, ham_a, str_a, drv_a);
  build(fresh, rb, board_b, ham_b, str_b, drv_b);
  CHECK_FALSE(x->fast.owned_by_host());
  differ = 0;
  double balance = 0.0;
  double prev = 0.0;
  for (int n = 0; n < 1500; ++n) {
    if (n == 900) {  // the dampers move through the former fast cluster's own update service
      CHECK(drv_a.set_engagement(0, 0.5) == 2);
      CHECK(drv_b.set_engagement(0, 0.5) == 2);
    }
    const double e0 = x->fast.energy();
    x->fast.step<true>();
    fresh.step<true>();
    const double e1 = x->fast.energy();
    const bdsm::ClusterAudit& au = x->fast.last_audit();
    const double den = std::max({e0, e1, std::fabs(au.ext_work) + au.dissipated, au.gross_work, prev, 1e-30});
    prev = au.gross_work;
    balance =
        std::max(balance, std::fabs((e1 - e0) - (au.ext_work - au.dissipated + au.parametric_work)) / den);
    std::vector<double> sa;
    std::vector<double> sb;
    for (int k = 0; k < 2; ++k)
      for (int m = 0; m < str_a[k].bank().modes(); ++m) {
        sa.push_back(str_a[k].bank().position(m));
        sa.push_back(str_a[k].bank().velocity(m));
        sb.push_back(str_b[k].bank().position(m));
        sb.push_back(str_b[k].bank().velocity(m));
      }
    sa.push_back(x->fast.contact_state(0).compression);
    sb.push_back(fresh.contact_state(0).compression);
    differ += same(sa, sb) && same(audit_of(x->fast.last_audit()), audit_of(fresh.last_audit())) ? 0 : 1;
  }
  INFO(differ << " steps differ; balance " << balance);
  CHECK(differ == 0);
  CHECK(balance < 1e-11);
  CHECK(drv_a.commits() == 2);
  CHECK(x->fast.string_dashpot_engaged(0));
}

// A group held by one host cluster refuses another cluster's add_substep_group and
// add_substep_string (-1, changing nothing), the other cluster's prepare() refuses its fast cluster
// (invalid_argument), and the other cluster's sync_boundaries() leaves it alone. The other cluster
// added the group (its group 0) and attached its first string (on the other cluster's own bank, at
// rest) while the group was free, before the rig's host took it and rebuilt its string list; it makes
// each call at step 93, in contact; the holder runs on bit for bit as a twin, with T3 (G2 and F6,
// damped and not). Then the holder adds its group again: refused too (a group already the cluster's),
// the group keeps its list, the holder stays prepared and renders on bit for bit, and the other
// cluster's add_substep_string still refuses. Before, the holder's own call emptied the list of the
// group it was stepping (the holder unprepared), and the strings it then attached again were
// stepped next to its first slots, which pointed at the same entries. Before, the other cluster's
// add_substep_group took the held group (its string list emptied while the holder kept stepping it)
// and add_substep_string rewrote its first string; only prepare() refused. And before, the other
// cluster's sync_boundaries() put the holder's first string's record on the other cluster's bank and
// moved its held flow with it: every later step differed.
TEST_CASE("Sub-stepping contract: a held group refuses another cluster's calls",
          "[substep][contract][owned]") {
  for (const bool damped : {true, false}) {
    for (const int note : {43, 89}) {
      typename bdsm::Cluster<double>::Capacity cap;
      cap.banks = 1;
      cap.strings = 2;  // the string attached while the group was free, and room for the refused calls
      cap.ports = 0;
      cap.junctions = 0;
      cap.contacts = 0;
      cap.terms = 0;
      cap.host_ports = 1;
      cap.substep_groups = 2;
      bdsm::HeapArena ab(bdsm::ModalBank<double>::required_bytes(1, 1) +
                         bdsm::Cluster<double>::required_bytes(cap) + 8 * bdsm::Arena::kAlign);
      bdsm::ModalBank<double> bank;
      REQUIRE(bank.init(ab, 1, 1, kFs) == bdsm::Status::ok);
      bdsm::ModeCoeffs bc;
      REQUIRE(bdsm::design_physical_mode(1.0, 1.0, 1e6, kFs, bc) == bdsm::Status::ok);
      bank.set_mode(0, bc);
      bank.set_weight(0, 0, 1.0);
      bank.prepare();
      bdsm::Cluster<double> other;
      REQUIRE(other.init(ab, cap, kFs) == bdsm::Status::ok);
      REQUIRE(other.add_bank(&bank) == 0);
      Shape s;
      s.note = note;
      s.dp = damped ? 2 : -1;
      s.spare = true;
      const Shape s0 = s;
      s.pre_host = &other;
      s.pre_string = true;
      auto x = make_rig<double>(s);
      auto y = make_rig<double>(s0);
      int group_call = 0;
      int string_call = 0;
      bdsm::Status prepared = bdsm::Status::ok;
      int differ = 0;
      double balance = 0.0;
      for (int n = 0; n < 600; ++n) {
        if (n == 90) {
          x->strike(4.0);
          y->strike(4.0);
        }
        if (n == 93) {
          group_call = other.add_substep_group(&x->group);
          string_call = other.add_substep_string(0, 0, 0, 0);
          prepared = other.prepare();
          other.sync_boundaries();
          CHECK(x->host.prepared());
          CHECK(x->fast.owned_by_host());
        }
        balance = std::max(balance, x->step<true>());
        (void)y->step<true>();
        differ += same(x->snapshot(), y->snapshot()) &&
                          same(audit_of(x->host.last_audit()), audit_of(y->host.last_audit()))
                      ? 0
                      : 1;
      }
      INFO((damped ? "damped" : "undamped")
           << " note " << note << ": add_substep_group " << group_call << ", add_substep_string "
           << string_call << ", prepare " << static_cast<int>(prepared) << "; group strings "
           << x->group.strings() << "; " << differ << " steps differ, balance " << balance);
      CHECK(group_call == -1);
      CHECK(string_call == -1);
      CHECK(prepared == bdsm::Status::invalid_argument);
      CHECK(x->group.strings() == x->strings());
      CHECK(differ == 0);
      CHECK(balance < 1e-11);
      // The holder's own add_substep_group of its group, then the other cluster's attach (the rig's
      // host has room for one more group and string: Shape::spare); then both keys step on.
      CHECK(x->host.add_substep_group(&x->group) == -1);
      CHECK(x->host.substep_groups() == 1);
      CHECK(x->group.strings() == x->strings());
      CHECK(x->host.prepared());
      CHECK(other.add_substep_string(0, 0, 0, 0) == -1);
      CHECK(x->group.strings() == x->strings());
      int after = 0;
      for (int n = 0; n < 100; ++n) {
        (void)x->step<false>();
        (void)y->step<false>();
        after += same(x->snapshot(), y->snapshot()) ? 0 : 1;
      }
      CHECK(after == 0);
    }
  }
}

// A group that a failed prepare() leaves to the client is the client's to give to another cluster,
// and the first host's init() then leaves it alone: a host releases only the groups it holds. The
// rig's host fails its prepare() on a fast string with a negative K_bb (the fast cluster's prepare()
// refuses it, unstable), which releases the group and the fast cluster; with the string restored,
// another cluster on the rig's board takes the group, attaches its strings as the rig's host did and
// holds it; the rig's host is initialized again. The other cluster still holds the group and the
// fast cluster: the group's init() refuses, and the other cluster steps them on, struck, with T3 (C4
// and F6, K = 2, undamped).
TEST_CASE("Sub-stepping contract: a host's init() leaves alone a group it no longer holds",
          "[substep][contract][owned]") {
  for (const int note : {60, 89}) {
    Shape s;
    s.note = note;
    s.dp = -1;
    auto x = make_rig<double>(s);
    bdsm::CBString<double>& str = x->str[0];
    const double k_bb = str.boundary_stiffness();
    str.set_boundary(str.boundary_mass(), -1.0);
    CHECK(x->host.prepare() == bdsm::Status::unstable);
    CHECK_FALSE(x->fast.owned_by_host());
    str.set_boundary(str.boundary_mass(), k_bb);
    typename bdsm::Cluster<double>::Capacity cap;
    cap.banks = 1;
    cap.strings = x->strings();
    cap.ports = 0;
    cap.junctions = 0;
    cap.contacts = 0;
    cap.terms = 0;
    cap.host_ports = 1;
    cap.substep_groups = 1;
    bdsm::HeapArena ab(2 * bdsm::Cluster<double>::required_bytes(cap) + 8 * bdsm::Arena::kAlign);
    bdsm::Cluster<double> other;
    REQUIRE(other.init(ab, cap, kFs) == bdsm::Status::ok);
    REQUIRE(other.add_bank(&x->board) == 0);
    REQUIRE(other.add_substep_group(&x->group) == 0);
    const double wh = std::sqrt(x->spec.horizontal_admittance_factor);
    for (int k = 0; k < x->strings(); ++k)
      REQUIRE(other.add_substep_string(0, k, 0, 0, k % 2 == 0 ? 1.0 : wh) == k);
    REQUIRE(other.prepare() == bdsm::Status::ok);
    CHECK(x->fast.owned_by_host());
    // The rig's host initialized again: the group and the fast cluster stay the other cluster's.
    REQUIRE(x->host.init(ab, cap, kFs) == bdsm::Status::ok);
    CHECK(x->fast.owned_by_host());
    bdsm::HeapArena spare(std::size_t{1} << 16);
    CHECK(x->group.init(spare, &x->fast, 2, 10) == bdsm::Status::invalid_argument);
    CHECK(spare.used() == 0);
    CHECK(x->fast.add_bank(&x->hammer) == -1);
    double balance = 0.0;
    double prev_gross = 0.0;
    for (int n = 0; n < 600; ++n) {
      if (n == 90) x->strike(4.0);
      const double e0 = other.energy();
      other.step<true>();
      const double e1 = other.energy();
      const bdsm::ClusterAudit& au = other.last_audit();
      const double err = (e1 - e0) - (au.ext_work - au.dissipated + au.parametric_work);
      const double den =
          std::max({e0, e1, std::fabs(au.ext_work) + au.dissipated, au.gross_work, prev_gross, 1e-30});
      prev_gross = au.gross_work;
      balance = std::max(balance, std::fabs(err) / den);
    }
    INFO("note " << note << ": balance " << balance << ", active steps " << x->group.active_steps());
    CHECK(balance < 1e-11);
    CHECK(x->group.active_steps() > 20);
    CHECK(other.prepared());
  }
}

namespace {

/// A host cluster's capacity for `strings` sub-stepped strings in `groups` groups on one bank.
bdsm::Cluster<double>::Capacity substep_host_capacity(int strings, int groups) {
  bdsm::Cluster<double>::Capacity cap;
  cap.banks = 1;
  cap.strings = strings;
  cap.ports = 0;
  cap.junctions = 0;
  cap.contacts = 0;
  cap.terms = 0;
  cap.host_ports = 1;
  cap.substep_groups = groups;
  return cap;
}

}  // namespace

// sync_boundaries() moves the records of the groups this cluster holds, and no other's. A cluster
// that added a group and attached a string while the group was free keeps the string's slot when the
// group changes hands; here the rig's host's init() released the group, which is then initialized
// again (its string list cleared), and the cluster's bank moves before its sync_boundaries(): the
// group's records stay as its init() left them, and the cluster's prepare() refuses the group. The
// prepare() that takes a group puts its strings' records on the host itself. Before, the sync moved
// the cleared first record and its held flow, and carried the fast string at index -1 (out of the
// fast cluster's range).
TEST_CASE("Sub-stepping contract: sync_boundaries() leaves alone a group this cluster does not hold",
          "[substep][contract][owned]") {
  Shape s;
  s.note = 89;
  s.dp = -1;
  auto x = make_rig<double>(s);
  int total = 0;
  for (int k = 0; k < x->strings(); ++k) total += bdsm::string_mode_count(x->polar(k), kFs);
  const bdsm::Cluster<double>::Capacity cap = substep_host_capacity(1, 1);
  bdsm::HeapArena ab(bdsm::ModalBank<double>::required_bytes(1, 1) +
                     2 * bdsm::Cluster<double>::required_bytes(cap) +
                     bdsm::SubstepGroup<double>::required_bytes(total, s.K) + 8 * bdsm::Arena::kAlign);
  REQUIRE(x->host.init(ab, cap, kFs) == bdsm::Status::ok);  // releases the group and the fast cluster
  CHECK_FALSE(x->fast.owned_by_host());
  bdsm::ModalBank<double> bank;
  REQUIRE(bank.init(ab, 1, 1, kFs) == bdsm::Status::ok);
  bdsm::ModeCoeffs bc;
  REQUIRE(bdsm::design_physical_mode(1.0, 1.0, 1e6, kFs, bc) == bdsm::Status::ok);
  bank.set_mode(0, bc);
  bank.set_weight(0, 0, 1.0);
  bank.prepare();
  bdsm::Cluster<double> other;
  REQUIRE(other.init(ab, cap, kFs) == bdsm::Status::ok);
  REQUIRE(other.add_bank(&bank) == 0);
  REQUIRE(other.add_substep_group(&x->group) == 0);
  REQUIRE(other.add_substep_string(0, 0, 0, 0) == 0);
  REQUIRE(x->group.init(ab, &x->fast, s.K, total) == bdsm::Status::ok);
  bank.set_state(0, 1e-6, 0.1);
  other.sync_boundaries();
  const bdsm::SubstepString<double>& st = x->group.string(0);
  INFO("first record after the sync: fast " << st.fast << ", u_b " << st.slow.u_b << ", v_b " << st.slow.v_b
                                            << ", held flow " << st.vhat);
  CHECK(x->group.strings() == 0);
  CHECK(st.fast == -1);
  CHECK(st.slow.u_b == 0.0);
  CHECK(st.slow.v_b == 0.0);
  CHECK(st.vhat == 0.0);
  CHECK(other.prepare() == bdsm::Status::invalid_argument);
}

// A host's init() releases every group it holds, also after prepare() failed partway twice in a row:
// the first failure leaves the held list out of index order, and the second takes a group from the
// list's head with another behind it. One cluster holds three rigs' groups (their hosts' init()
// released them; the strings on the first rig's board); the middle rig's fast string 0 made unstable
// (K_bb < 0: its fast cluster's prepare() refuses it), the cluster's prepare() fails twice, and with
// the string restored its init() releases the three groups and their fast clusters, which another
// cluster then takes and steps, struck, with T3 (C7, E7 and G#7, K = 2, one unison string each).
TEST_CASE("Sub-stepping contract: a host's init() releases every group after failed prepare() calls",
          "[substep][contract][owned]") {
  std::unique_ptr<Rig<double>> x[3];
  const int notes[3] = {100, 104, 108};
  for (int r = 0; r < 3; ++r) {
    Shape s;
    s.note = notes[r];
    s.unison = 1;
    s.dp = -1;
    x[r] = make_rig<double>(s);
  }
  const int ns = x[0]->strings();
  const bdsm::Cluster<double>::Capacity cap = substep_host_capacity(3 * ns, 3);
  bdsm::HeapArena ab(6 * bdsm::Cluster<double>::required_bytes(cap) + 16 * bdsm::Arena::kAlign);
  for (auto& r : x) REQUIRE(r->host.init(ab, cap, kFs) == bdsm::Status::ok);
  const double wh = std::sqrt(x[0]->spec.horizontal_admittance_factor);
  auto attach = [&](bdsm::Cluster<double>& c) {
    REQUIRE(c.init(ab, cap, kFs) == bdsm::Status::ok);
    REQUIRE(c.add_bank(&x[0]->board) == 0);
    for (int r = 0; r < 3; ++r) {
      REQUIRE(c.add_substep_group(&x[r]->group) == r);
      for (int k = 0; k < ns; ++k)
        REQUIRE(c.add_substep_string(r, k, 0, 0, k % 2 == 0 ? 1.0 : wh) == ns * r + k);
    }
  };
  bdsm::Cluster<double> host;
  attach(host);
  REQUIRE(host.prepare() == bdsm::Status::ok);
  bdsm::CBString<double>& str = x[1]->str[0];
  const double k_bb = str.boundary_stiffness();
  str.set_boundary(str.boundary_mass(), -1.0);
  CHECK(host.prepare() == bdsm::Status::unstable);
  CHECK(host.prepare() == bdsm::Status::unstable);
  str.set_boundary(str.boundary_mass(), k_bb);
  CHECK(x[0]->fast.owned_by_host());
  CHECK_FALSE(x[1]->fast.owned_by_host());
  CHECK(x[2]->fast.owned_by_host());
  REQUIRE(host.init(ab, cap, kFs) == bdsm::Status::ok);
  for (int r = 0; r < 3; ++r) {
    INFO("rig " << r);
    CHECK_FALSE(x[r]->fast.owned_by_host());
  }
  bdsm::Cluster<double> next;
  attach(next);
  REQUIRE(next.prepare() == bdsm::Status::ok);
  double balance = 0.0;
  double prev_gross = 0.0;
  for (int n = 0; n < 400; ++n) {
    if (n == 90)
      for (auto& r : x) r->strike(4.0);
    const double e0 = next.energy();
    next.step<true>();
    const double e1 = next.energy();
    const bdsm::ClusterAudit& au = next.last_audit();
    const double err = (e1 - e0) - (au.ext_work - au.dissipated + au.parametric_work);
    const double den =
        std::max({e0, e1, std::fabs(au.ext_work) + au.dissipated, au.gross_work, prev_gross, 1e-30});
    prev_gross = au.gross_work;
    balance = std::max(balance, std::fabs(err) / den);
  }
  INFO("balance " << balance);
  CHECK(balance < 1e-11);
  for (auto& r : x) CHECK(r->group.active_steps() > 0);
}

// ------------------------------------------------------------------ a key initialized again

namespace {

/// An arena on memory the test owns (Arena's protected constructor): a key's first arena can be
/// overwritten before its second init, as a freed block handed out again would be.
class BufferArena final : public bdsm::Arena {
 public:
  BufferArena(void* p, std::size_t bytes) noexcept : bdsm::Arena(p, bytes) {}
};

constexpr int kRender = 2400;  // samples rendered after a key's second init

bdsm::StringKeySpec key_spec(int note, int unison, int K) {
  bdsm::StringKeySpec s = bdsm::default_piano_key(note, kFs);
  s.unison = unison;
  s.substeps = K;
  return s;
}

/// The top keys C8, G#7, E7, ... (no dampers), sub-stepped at K.
bdsm::KeyChordSpec chord_spec(int keys, int K) {
  bdsm::KeyChordSpec cs;
  cs.fs = kFs;
  cs.keys = keys;
  for (int k = 0; k < keys; ++k) {
    cs.key[k] = bdsm::default_piano_key(108 - 4 * k, kFs);
    cs.key[k].substeps = K;
  }
  return cs;
}

bdsm::BridgeKeySpec bridge_spec(int note, int K) {
  bdsm::BridgeKeySpec s = bdsm::default_bridge_key(note, kFs);
  s.key.substeps = K;
  return s;
}

/// Strike the key (every key of a chord) and render n samples with the audit.
template <class Key>
std::vector<float> struck(Key& key, int n) {
  if constexpr (std::is_same_v<Key, bdsm::KeyChord<double>>) {
    for (int k = 0; k < key.spec().keys; ++k) REQUIRE(key.strike_velocity(k, 100.0));
  } else {
    REQUIRE(key.strike_velocity(100.0));
  }
  std::vector<float> y(static_cast<std::size_t>(n));
  key.template process<true>(y.data(), n);
  return y;
}

/// How a key's second init finds the arena of its first: freed (a use after free, which the ASan
/// job reports), overwritten with zeros (in any build), or reset for the second init
/// (Arena::reset(): the parts the key carves first take the first init's memory).
enum class Again { freed, zeroed, reset };

/// A key initialized with `first`, struck and run 200 samples (its host holds its groups), then
/// initialized again with `second` as `how` says. Returns the second init's status; on ok, `y` is
/// the key's render then (struck, kRender samples) and `t3` its balance.
template <class Key, class Spec>
bdsm::Status init_again(const Spec& first, const Spec& second, Again how, std::vector<float>& y, double& t3) {
  const std::size_t b1 = Key::required_bytes(first);
  const std::size_t b2 = Key::required_bytes(second);
  REQUIRE(b1 > 0);
  REQUIRE(b2 > 0);
  auto key = std::make_unique<Key>();
  const auto again = [&](bdsm::Arena& a) {
    const bdsm::Status st = key->init(a, second);
    if (st == bdsm::Status::ok) {
      y = struck(*key, kRender);
      t3 = key->max_balance_error();
    }
    return st;
  };
  if (how == Again::freed) {
    auto a1 = std::make_unique<bdsm::HeapArena>(b1);
    REQUIRE(key->init(*a1, first) == bdsm::Status::ok);
    (void)struck(*key, 200);
    a1.reset();
    bdsm::HeapArena a2(b2);
    return again(a2);
  }
  if (how == Again::zeroed) {
    std::vector<std::byte> m1(b1 + bdsm::Arena::kAlign);
    std::vector<std::byte> m2(b2 + bdsm::Arena::kAlign);
    BufferArena a1(m1.data(), m1.size());
    REQUIRE(key->init(a1, first) == bdsm::Status::ok);
    (void)struck(*key, 200);
    std::fill(m1.begin(), m1.end(), std::byte{0});
    BufferArena a2(m2.data(), m2.size());
    return again(a2);
  }
  bdsm::HeapArena a(b1 + b2);
  REQUIRE(key->init(a, first) == bdsm::Status::ok);
  (void)struck(*key, 200);
  a.reset();
  return again(a);
}

/// The render of a key initialized once with `spec`, on a fresh arena.
template <class Key, class Spec>
std::vector<float> fresh_render(const Spec& spec) {
  bdsm::HeapArena a(Key::required_bytes(spec));
  auto key = std::make_unique<Key>();
  REQUIRE(key->init(a, spec) == bdsm::Status::ok);
  return struck(*key, kRender);
}

template <class Key, class Spec>
void check_init_again(const char* what, const Spec& first, const Spec& second, Again how) {
  std::vector<float> y;
  double t3 = -1.0;
  const bdsm::Status st = init_again<Key>(first, second, how, y, t3);
  const std::vector<float> want = fresh_render<Key>(second);
  const bool same_render =
      y.size() == want.size() && std::memcmp(y.data(), want.data(), y.size() * sizeof(float)) == 0;
  INFO(what << ", "
            << (how == Again::freed    ? "freed"
                : how == Again::zeroed ? "zeroed"
                                       : "reset")
            << ": second init " << static_cast<int>(st) << ", the fresh key's render " << same_render
            << ", T3 " << t3);
  CHECK(st == bdsm::Status::ok);
  CHECK(same_render);
  CHECK(t3 >= 0.0);
  CHECK(t3 < 1e-11);
}

}  // namespace

// A key initialized again: its host cluster's init() releases the groups it holds through the
// groups themselves, reading nothing of its previous arena, which the key's parts carved before the
// host (StringKey's and BridgeKey's board, hammer and strings, KeyChord's board) may have taken over,
// or which may be gone. Each key, initialized, struck and run 200 samples, then initialized again on
// a new arena after its first was freed or zeroed, or (StringKey) on its first after Arena::reset()
// with a larger key, renders bit for bit as the key initialized once on a fresh arena, with T3.
// Before, the host's init() walked the group list it had carved in its previous arena: freed, a use
// after free (ASan, StringKey and KeyChord); zeroed, the list read as null, the groups stayed held
// and the keys' init() failed; reset, a write through a garbage pointer.
TEST_CASE("Sub-stepping contract: a key initialized again reads nothing of its previous arena",
          "[substep][contract][owned][reinit]") {
  SECTION("StringKey, freed") {
    check_init_again<bdsm::StringKey<double>>("C6 unison 3, K 2", key_spec(84, 3, 2), key_spec(84, 3, 2),
                                              Again::freed);
  }
  SECTION("StringKey, zeroed") {
    check_init_again<bdsm::StringKey<double>>("C6 unison 3, K 2", key_spec(84, 3, 2), key_spec(84, 3, 2),
                                              Again::zeroed);
  }
  SECTION("StringKey, reset with a larger key") {
    check_init_again<bdsm::StringKey<double>>("E7 unison 1 then F#1 unison 3, K 2", key_spec(100, 1, 2),
                                              key_spec(30, 3, 2), Again::reset);
  }
  SECTION("KeyChord, freed") {
    check_init_again<bdsm::KeyChord<double>>("3 keys, K 2", chord_spec(3, 2), chord_spec(3, 2), Again::freed);
  }
  SECTION("KeyChord, zeroed") {
    check_init_again<bdsm::KeyChord<double>>("3 keys, K 2", chord_spec(3, 2), chord_spec(3, 2),
                                             Again::zeroed);
  }
  SECTION("BridgeKey, freed") {
    check_init_again<bdsm::BridgeKey<double>>("E7, K 2", bridge_spec(100, 2), bridge_spec(100, 2),
                                              Again::freed);
  }
  SECTION("BridgeKey, zeroed") {
    check_init_again<bdsm::BridgeKey<double>>("E7, K 2", bridge_spec(100, 2), bridge_spec(100, 2),
                                              Again::zeroed);
  }
}

// ------------------------------------------------------------------ a commit that retunes

namespace {

/// What a retune changes (each one the commit must find): the tension (the modes and K_bb = T / L:
/// M4's tension changes), the modes alone, K_bb alone, the hammer's port moved (its weights and psi),
/// psi alone (the pickup port's), the hammer port's weights alone (psi kept: the bank's coefficient
/// count is then the only sign of the change), M_bb alone, or the last port's psi alone (the felt's
/// on a damped string: the dashpot's psi_d).
enum class Kind { tension, modes, kbb, port, psi, weights, mbb, last_psi };

/// A retune as a commit hook: each string's constants changed as `kind` says, for its tension times
/// `ratio` (the modes designed again at its bank's rate), its M_bb times `ratio`, or its port moved
/// by (ratio - 1) L; the
/// string is re-prepared (as every hook leaves it) and keeps its dashpot's c. The coefficients and
/// weights are computed outside the hook (the design functions and std::sin are no nonblocking
/// functions).
template <class T>
struct Retune {
  Rig<T>* rig = nullptr;
  Kind kind = Kind::tension;
  double x0 = 0.0;  // the moved port's position (Kind::port, Kind::psi, Kind::weights, Kind::last_psi)
  std::vector<std::vector<bdsm::ModeCoeffs>> modes;
  std::vector<std::vector<double>> weights;
  std::vector<double> kbb;
  std::vector<double> mbb;
  int commits = 0;

  Retune(Rig<T>& r, double ratio, Kind k = Kind::tension) : rig(&r), kind(k) {
    const int port = kind == Kind::port || kind == Kind::weights ? 0
                     : kind == Kind::last_psi                    ? r.sh.P - 1
                                                                 : 1;
    x0 = r.pos[port] + (ratio - 1.0);
    for (int s = 0; s < r.strings(); ++s) {
      bdsm::StringPhysics sp = r.polar(s);
      sp.tension_n *= ratio;
      const bdsm::ModalBank<T>& b = r.str[s].bank();
      const double m = 0.5 * bdsm::string_mu(sp) * sp.length_m;
      std::vector<bdsm::ModeCoeffs> c(static_cast<std::size_t>(b.modes()));
      std::vector<double> w(static_cast<std::size_t>(b.modes()));
      for (int n = 0; n < b.modes(); ++n) {
        REQUIRE(bdsm::design_resonant_mode(bdsm::string_mode_freq(sp, n + 1),
                                           bdsm::string_mode_decay(sp, n + 1), m, b.fs(),
                                           c[static_cast<std::size_t>(n)]) == bdsm::Status::ok);
        w[static_cast<std::size_t>(n)] = std::sin((n + 1) * bdsmtest::kPi * x0);
      }
      modes.push_back(c);
      weights.push_back(w);
      kbb.push_back(sp.tension_n / sp.length_m);
      mbb.push_back(ratio * r.str[s].boundary_mass());
    }
  }
  /// Retune rig string k (in the hook, or outside it).
  void apply(int k) noexcept BDSM_NONBLOCKING {
    bdsm::CBString<T>& s = rig->str[k];
    const bdsm::ModeCoeffs* c = modes.data()[static_cast<std::size_t>(k)].data();
    const double* w = weights.data()[static_cast<std::size_t>(k)].data();
    if (kind == Kind::tension || kind == Kind::modes)
      for (int n = 0; n < s.bank().modes(); ++n) s.bank().set_mode(n, c[n]);
    if (kind == Kind::tension || kind == Kind::kbb)
      s.set_boundary(s.boundary_mass(), kbb.data()[static_cast<std::size_t>(k)]);
    if (kind == Kind::port || kind == Kind::weights)
      for (int n = 0; n < s.bank().modes(); ++n) s.bank().set_weight(0, n, w[n]);
    if (kind == Kind::mbb) s.set_boundary(mbb.data()[static_cast<std::size_t>(k)], s.boundary_stiffness());
    if (kind == Kind::port) s.set_psi(0, x0);
    if (kind == Kind::psi) s.set_psi(1, x0);
    if (kind == Kind::last_psi) s.set_psi(s.interior_ports() - 1, x0);
    (void)s.prepare();
  }
  /// The hook: retunes the committed string.
  static void commit(void* ctx, int s) noexcept BDSM_NONBLOCKING {
    auto* self = static_cast<Retune*>(ctx);
    for (int k = 0; k < self->rig->strings(); ++k)
      if (self->rig->outer[k] == s) self->apply(k);
    ++self->commits;
  }
  /// Stage every string's retune for the next host update (and the hook for it).
  void stage() {
    rig->host.set_string_commit_hook(&Retune::commit, this);
    for (int k = 0; k < rig->strings(); ++k)
      REQUIRE(rig->host.stage_string_update(rig->outer[k]) == bdsm::Status::ok);
  }
};

}  // namespace

// A commit whose hook retunes the strings (their modes and K_bb, 1% more tension: M4's tension
// changes; M_bb alone, 1% more; the last port's psi alone, moved by 0.01: the felt's on a damped
// string, whose dampers then stay down): the group's tables of each string are rebuilt from its new
// constants at the commit, as prepare() builds them. The K = 1 key retuned at a control tick, while
// ringing and in contact, stays the host-rate key retuned alike (G2, C4, F6; unison 1 and 3; damped
// and not) within 1e-12 of the board's peak, and T3 holds across the commits with their parametric
// work (the retune changes the strings' stored energy). Before, the commit took the retuned string's
// Z^(K) from the prepare()-time tables (the old modes' A^K and x_r) while the fast cluster ran the
// new modes: the K = 1 key departed at the retune, by 0.16 to 0.60 of the board's peak, and T3
// reached 1.1e-9. The commit finds the other two retunes only by its check of M_bb and of the last
// port's psi: without the first (the review's mutant V21) the K = 1 key departs by up to 1.2e-3 of
// the peak (G2, unison 3), without the second (V23) by up to 3.0e-3 (G2, unison 3, damped).
TEST_CASE("Sub-stepping contract: a retune at a commit is the host-rate key's at K = 1",
          "[substep][contract][retune]") {
  for (const Kind kind : {Kind::tension, Kind::mbb, Kind::last_psi}) {
    double worst = 0.0;
    for (const bool damped : {true, false}) {
      for (const int note : {43, 60, 89}) {
        for (const int unison : {1, 3}) {
          for (const int at : {64, 320}) {  // in contact, and ringing
            Shape s;
            s.note = note;
            s.unison = unison;
            s.dp = damped ? 2 : -1;
            Shape s0 = s;
            s0.K = 0;
            s.K = 1;
            auto h = make_rig<double>(s0);
            auto o = make_rig<double>(s);
            Retune<double> rh(*h, 1.01, kind);
            Retune<double> ro(*o, 1.01, kind);
            Agreement ag;
            double balance = 0.0;
            for (int n = 0; n < 1200; ++n) {
              if (n == 60) {
                for (Rig<double>* x : {h.get(), o.get()}) {
                  // The felt's psi retuned with the dampers down: its dashpot acts there.
                  if (damped && kind != Kind::last_psi) REQUIRE(x->drv.lift_now(0) == bdsm::Status::ok);
                  x->strike(4.0);
                }
              }
              if (n == at) {  // staged at a tick: the step's own update commits it
                rh.stage();
                ro.stage();
              }
              (void)h->step<false>();
              balance = std::max(balance, o->step<true>());
              ag.add(*o, *h, false);
            }
            INFO("retune " << static_cast<int>(kind) << ", " << (damped ? "damped" : "undamped") << " note "
                           << note << " unison " << unison << ", retuned at " << at
                           << ": K = 1 against the host rate " << ag.board() << " of the peak, "
                           << "compressions " << ag.gap() << ", balance " << balance);
            CHECK(ro.commits == 2 * unison);
            CHECK(rh.commits == 2 * unison);
            CHECK(ag.board() <= 1e-12);
            CHECK(balance < 1e-11);
            CHECK(o->host.newton_failures() == 0);
            worst = std::max(worst, ag.board());
          }
        }
      }
    }
    INFO("retune " << static_cast<int>(kind) << ": worst " << worst << " of the board's peak");
    CHECK(worst <= 1e-12);
  }
}

// The rebuilt tables are prepare()'s, bit for bit: a K = 2 key retuned at a commit, against a twin
// that retunes its strings outside any commit and is prepared again (its group's tables then come
// from prepare(), which keeps the held flows and puts each fast record on its string's), for each
// constant a retune can change alone (the modes, K_bb, a port's weights with its psi, psi, a port's
// weights alone) and the tension (the modes and K_bb); a value commit (update_string_impedances) of a
// retune made outside the hook rebuilds them as the hook's commit does, bit for bit in every state
// and audit after. With the retune at K = 2 and 4 the key agrees with the explicit reference retuned
// alike, and T3 holds. Before, every kind of retune left the commit on the tables of the old
// constants, and the key left the reference retuned alike by 0.18 of the board's peak (T3 4.9e-10).
TEST_CASE("Sub-stepping contract: a retune's tables are prepare()'s, through the hook or a value commit",
          "[substep][contract][retune]") {
  for (const bool damped : {true, false}) {
    for (const Kind kind : {Kind::tension, Kind::modes, Kind::kbb, Kind::port, Kind::psi, Kind::weights,
                            Kind::mbb, Kind::last_psi}) {
      Shape s;
      s.note = 60;
      s.dp = damped ? 2 : -1;
      s.K = 2;
      auto x = make_rig<double>(s);
      auto y = make_rig<double>(s);
      auto v = make_rig<double>(s);
      const double ratio =
          kind == Kind::port || kind == Kind::psi || kind == Kind::weights || kind == Kind::last_psi ? 1.02
                                                                                                     : 1.01;
      Retune<double> rx(*x, ratio, kind);
      Retune<double> ry(*y, ratio, kind);
      Retune<double> rv(*v, ratio, kind);
      for (auto* r : {x.get(), y.get(), v.get()}) {
        if (damped) REQUIRE(r->drv.lift_now(0) == bdsm::Status::ok);
        r->strike(4.0);
        for (int n = 0; n < 300; ++n) r->step<false>();
      }
      rx.stage();
      REQUIRE(x->host.apply_host_updates() == bdsm::Status::ok);
      std::vector<double> held(static_cast<std::size_t>(y->strings()));
      for (int k = 0; k < y->strings(); ++k) {
        ry.apply(k);
        held[static_cast<std::size_t>(k)] = y->group.string(k).vhat;
      }
      REQUIRE(y->host.prepare() == bdsm::Status::ok);
      std::vector<int> list;
      for (int k = 0; k < v->strings(); ++k) {
        rv.apply(k);
        list.push_back(v->outer[k]);
      }
      REQUIRE(v->host.update_string_impedances(list) == bdsm::Status::ok);
      CHECK(rx.commits == x->strings());
      CHECK(rv.commits == 0);  // a value commit runs no hook
      for (int k = 0; k < x->strings(); ++k) {
        const bdsm::SubstepString<double>& a = x->group.string(k);
        const bdsm::SubstepString<double>& b = y->group.string(k);
        const bdsm::SubstepString<double>& c = v->group.string(k);
        INFO((damped ? "damped" : "undamped") << ", retune " << static_cast<int>(kind) << ", string " << k);
        CHECK(b.vhat == held[static_cast<std::size_t>(k)]);  // prepare() keeps the held flow
        CHECK(y->str[k].v_b() == b.vhat);                    // and the fast record on it
        for (std::size_t i = 0; i < static_cast<std::size_t>(a.modes); ++i) {
          CHECK(a.c[i] == b.c[i]);
          CHECK(a.aqq[i] == b.aqq[i]);
          CHECK(a.aqv[i] == b.aqv[i]);
          CHECK(a.avq[i] == b.avq[i]);
          CHECK(a.avv[i] == b.avv[i]);
          CHECK(a.fa[i] == b.fa[i]);
          CHECK(a.fb[i] == b.fb[i]);
          CHECK(a.avv[i] == c.avv[i]);
          CHECK(a.fa[i] == c.fa[i]);
        }
        CHECK(a.mc2 == b.mc2);
        CHECK(a.xr0 == b.xr0);
        CHECK(a.xr == b.xr);
        CHECK(a.slow.Z == b.slow.Z);
        CHECK(a.slow.k_bb == b.slow.k_bb);
        CHECK(a.slow.m_bb == b.slow.m_bb);
        CHECK(a.slow.schur_mass == b.slow.schur_mass);
        CHECK(a.slow.Z == c.slow.Z);
        for (int t = 0; t < a.ports; ++t) {
          CHECK(a.W[t] == b.W[t]);
          CHECK(a.psi[t] == b.psi[t]);
        }
        if (damped) {
          CHECK(a.psid == b.psid);
          CHECK(a.ydd == b.ydd);
          CHECK(a.dterm == b.dterm);
          for (int j = 0; j < 2; ++j) {
            CHECK(a.ell[j] == b.ell[j]);
            CHECK(a.pij[j] == b.pij[j]);
            CHECK(a.ku[j] == b.ku[j]);
            CHECK(a.er[j] == b.er[j]);
          }
          for (std::size_t i = 0; i < 2 * static_cast<std::size_t>(a.modes); ++i) {
            CHECK(a.phq[i] == b.phq[i]);
            CHECK(a.phv[i] == b.phv[i]);
            CHECK(a.uq[i] == b.uq[i]);
            CHECK(a.uv[i] == b.uv[i]);
          }
          for (int t = 0; t < a.ports; ++t) {
            CHECK(a.G0[t] == b.G0[t]);
            CHECK(a.G[t] == b.G[t]);
          }
        }
        CHECK(a.e_rel == b.e_rel);
      }
      for (int c = 0; c < s.unison; ++c) {
        const bdsm::SubstepContact& ca = x->group.run_contact(c);
        const bdsm::SubstepContact& cb = y->group.run_contact(c);
        for (int t = 0; t < ca.n_str; ++t) {
          CHECK(ca.w_abs[t] == cb.w_abs[t]);
          CHECK(ca.w_jump[t] == cb.w_jump[t]);
          CHECK(ca.c_psi[t] == cb.c_psi[t]);
        }
      }
      int differ = 0;
      double balance = 0.0;
      for (int n = 0; n < 600; ++n) {
        balance = std::max(balance, x->step<true>());
        (void)v->step<true>();
        differ += same(x->snapshot(), v->snapshot()) &&
                          same(audit_of(x->host.last_audit()), audit_of(v->host.last_audit()))
                      ? 0
                      : 1;
      }
      INFO((damped ? "damped" : "undamped")
           << ", retune " << static_cast<int>(kind) << ": the value commit differs at " << differ
           << " steps; balance " << balance);
      CHECK(differ == 0);
      CHECK(balance < 1e-11);
    }
  }
  // The explicit reference retuned alike, at K = 2 and 4 (one run a step counted where the other idles).
  for (const int K : {2, 4}) {
    Shape s;
    s.note = 60;
    s.K = K;
    auto a = make_rig<double>(s);
    auto r = make_rig<double>(s);
    r->group.set_explicit_reference(true);
    Retune<double> ra(*a, 0.995);
    Retune<double> rr(*r, 0.995);
    Agreement ag;
    double balance = 0.0;
    int idle = 0, miscounted = 0;  // steps a idles through, and those of them r counts other than one run for
    for (int n = 0; n < 1200; ++n) {
      if (n == 60)
        for (auto* x : {a.get(), r.get()}) {
          REQUIRE(x->drv.lift_now(0) == bdsm::Status::ok);
          x->strike(4.0);
        }
      if (n == 64 || n == 640) {
        ra.stage();
        rr.stage();
      }
      balance = std::max(balance, a->step<true>());
      (void)r->step<false>();
      ag.add(*a, *r, true);
      if (!a->group.last_active()) {
        ++idle;
        miscounted += r->group.last_runs() == 1 ? 0 : 1;
      }
    }
    CHECK(idle > 100);
    CHECK(miscounted == 0);  // last_runs(): not the run the reference makes from the solved flow
    INFO("K " << K << ": reference board " << ag.board() << ", states " << ag.state() << ", balance "
              << balance);
    CHECK(ag.board() <= 1e-11);
    CHECK(ag.state() <= 1e-11);
    CHECK(balance < 1e-11);
  }
}

// A hook that changes the modes and leaves the string unprepared (its bank's Y0 stale): the commit
// cannot rebuild the group's tables from it, so the update fails as a failed update does (unstable,
// the cluster unprepared and its step a no-op) until prepare(), which takes the string as it is.
TEST_CASE("Sub-stepping contract: a retuning hook that leaves the string unprepared fails the update",
          "[substep][contract][retune]") {
  Shape s;
  s.unison = 1;
  auto r = make_rig<double>(s);
  struct Half {
    Rig<double>* rig;
    bdsm::ModeCoeffs c;
    static void commit(void* ctx, int) noexcept BDSM_NONBLOCKING {
      auto* self = static_cast<Half*>(ctx);
      self->rig->str[0].bank().set_mode(0, self->c);  // not re-prepared
    }
  };
  Half half{r.get(), {}};
  const bdsm::StringPhysics sp = r->polar(0);
  REQUIRE(bdsm::design_resonant_mode(1.01 * bdsm::string_mode_freq(sp, 1), bdsm::string_mode_decay(sp, 1),
                                     0.5 * bdsm::string_mu(sp) * sp.length_m, r->str[0].bank().fs(),
                                     half.c) == bdsm::Status::ok);
  for (int n = 0; n < 100; ++n) r->step<false>();
  r->host.set_string_commit_hook(&Half::commit, &half);
  REQUIRE(r->host.stage_string_update(r->outer[0]) == bdsm::Status::ok);
  CHECK(r->host.apply_host_updates() == bdsm::Status::unstable);
  CHECK_FALSE(r->host.prepared());
  REQUIRE(r->host.prepare() == bdsm::Status::ok);
  double balance = 0.0;
  for (int n = 0; n < 200; ++n) balance = std::max(balance, r->step<true>());
  CHECK(balance < 1e-11);
}

// ------------------------------------------------------------------ the fused pass's shapes

// The fused idle pass (substep_idle.hpp: fused_idle, dispatched on the interior ports P and K; called
// from cluster_substep.hpp's substep_idle_commit) at the shapes StringKey does not build: P = 1, 2 and
// 4 interior ports, the dashpot on each port, the hammer's contact on another port (or none), K = 2
// (its efforts' loop unrolled) and 5 (at run time).
// In lockstep with the explicit reference (the dampers lifted, then engaged at 0.6 and ramped to
// full, the board driven, a strike where there is a hammer), within 1e-11 of the peaks, and T3. A P = 2
// string taken as P = 1 (mutant N16b) or a P = 4 one as P = 3 (N16c) drops the last port's
// displacement change, which the contact on it reads: the reference then departs by 2.9e-7.
TEST_CASE("Sub-stepping contract: the fused idle pass at 1, 2 and 4 ports, the dashpot on each",
          "[substep][contract][ports]") {
  int shapes = 0;
  double worst = 0.0;
  for (const int P : {1, 2, 4}) {
    for (int dp = 0; dp < P; ++dp) {
      for (int hp = -1; hp < P; ++hp) {
        if (hp == dp) continue;
        for (const int K : {2, 5}) {
          for (const int unison : {1, 3}) {
            if (unison == 3 && (hp < 0 || K != 2 || hp != P - 1)) continue;
            Shape s;
            s.note = (P + dp + K) % 2 == 0 ? 60 : 84;
            s.unison = unison;
            s.K = K;
            s.P = P;
            s.hp = hp;
            s.dp = dp;
            auto a = make_rig<double>(s);
            auto r = make_rig<double>(s);
            r->group.set_explicit_reference(true);
            Agreement ag;
            double balance = 0.0;
            for (int n = 0; n < 1500; ++n) {
              for (Rig<double>* x : {a.get(), r.get()}) {
                if (n == 40 && hp >= 0) {
                  if (unison == 3) REQUIRE(x->drv.lift_now(0) == bdsm::Status::ok);
                  x->strike(4.0);
                }
                if (n == 47) REQUIRE(x->drv.lift_now(0) == bdsm::Status::ok);
                if (n == 49) {
                  (void)x->drv.set_engagement(0, 0.6);
                  REQUIRE(x->host.apply_host_updates() == bdsm::Status::ok);
                }
                if (n >= 300 && n % bdsm::kControlPeriod == 0)
                  (void)x->drv.set_engagement(0, std::min(1.0, (n - 300) / 600.0));
                x->host.external_bank_effort(0, 0, 0.05 * std::sin(2.0 * bdsmtest::kPi * 210.0 * n / kFs));
              }
              balance = std::max(balance, a->step<true>());
              (void)r->step<false>();
              ag.add(*a, *r, true);
            }
            INFO("P " << P << " damper on " << dp << " hammer on " << hp << " K " << K << " unison " << unison
                      << ": board " << ag.board() << ", states " << ag.state() << ", compressions "
                      << ag.gap() << ", balance " << balance);
            CHECK(ag.board() <= 1e-11);
            CHECK(ag.state() <= 1e-11);
            CHECK(ag.gap() <= 1e-11);
            CHECK(balance < 1e-11);
            CHECK(a->group.idle_steps() > 500);
            CHECK(a->host.newton_failures() == 0);
            worst = std::max({worst, ag.board(), ag.state()});
            ++shapes;
          }
        }
      }
    }
  }
  INFO(shapes << " shapes, worst " << worst);
  CHECK(shapes == 46);
}

// ------------------------------------------------------------------ mixed engagement

namespace {

/// The "can close" bound of contact c at the group's committed flows (as test_substep_dampers'),
/// with or without the dashpot's term.
double rate_bound(const bdsm::SubstepGroup<double>& g, int c, bool dash_term) {
  const bdsm::SubstepContact& sc = g.run_contact(c);
  double rate = sc.rate0;
  for (int t = 0; t < sc.n_str; ++t) {
    const bdsm::SubstepString<double>& st = g.string(sc.str[t]);
    rate =
        bdsm::fmadd(sc.w_jump[t], std::fabs(st.vhat - st.vhat_prev), bdsm::fmadd(sc.c_psi[t], st.vhat, rate));
    if (dash_term && st.engaged) rate = bdsm::fmadd(sc.w_abs[t] * st.dterm, std::fabs(st.vhat), rate);
  }
  return rate;
}

}  // namespace

// The predicate's dashpot term with a group committed to mixed engagement: the horizontal string
// lifted and committed last, the vertical one engaged. The scene that needs the term
// (test_substep_dampers: strings at rest on a heavy free board moving at -1 mm/s toward the hammer,
// the felt away from the hammer's span) then needs it for the vertical string alone: an idle step's
// compression change can exceed T times the bound without the term. With the hammer placed between the
// two, the group runs (closable) and no idle step ends closed. A count of the engaged strings taken
// from the last commit alone (mutant N6: 0 here) drops the term and the idle step ends closed.
TEST_CASE("Sub-stepping contract: the predicate's dashpot term with mixed engagement",
          "[substep][contract][predicate]") {
  const double T = 1.0 / kFs;
  int scenes = 0;
  for (const int note : {60, 84}) {
    for (const double pos : {0.2, 0.3, 0.6, 0.7, 0.87}) {
      auto build = [note, pos] {
        Shape s;
        s.note = note;
        s.unison = 1;
        s.felt = pos;
        s.old_strings = true;  // which places are such scenes hangs on the string
        s.free_board = true;
        auto r = make_rig<double>(s);
        r->use_targets();  // string 1 (horizontal) lifted, committed alone: the group's last commit
        r->target[1] = 0.0;
        REQUIRE(r->host.stage_string_update(r->outer[1]) == bdsm::Status::ok);
        REQUIRE(r->host.apply_host_updates() == bdsm::Status::ok);
        REQUIRE(r->group.dashpot_engaged(0));
        REQUIRE_FALSE(r->group.dashpot_engaged(1));
        r->board.set_state(0, 0.0, -1e-3);
        r->host.sync_boundaries();
        return r;
      };
      // An idle step with the hammer far below: the true compression change, and T times the bound
      // with and without the term (the step's own: the flows are constant).
      auto dry = build();
      dry->cc().set_contact_compression(dry->con[0], -1e-3);
      (void)dry->step<false>();
      REQUIRE_FALSE(dry->group.last_active());
      const double dd = dry->cc().contact_state(dry->con[0]).compression + 1e-3;
      const double without = T * (1.0 + 1e-6) * std::max(rate_bound(dry->group, 0, false), 0.0);
      const double with = T * (1.0 + 1e-6) * std::max(rate_bound(dry->group, 0, true), 0.0);
      INFO("note " << note << ", felt at " << pos << " L: change " << dd
                   << " m, T x the bound without the term " << without << " m, with it " << with << " m");
      CHECK(dd <= with);
      if (!(dd > without)) continue;
      ++scenes;
      auto r = build();
      r->cc().set_contact_compression(r->con[0], -0.5 * (dd + without));
      double worst = r->step<true>();
      CHECK(r->group.last_active());  // closable: the group ran
      CHECK(r->group.contact_substeps(0) > 0);
      for (int n = 0; n < 48; ++n) {
        worst = std::max(worst, r->step<true>());
        CHECK_FALSE((!r->group.last_active() && r->cc().contact_state(r->con[0]).compression > 0.0));
      }
      INFO("balance " << worst);
      CHECK(worst < 1e-11);
      CHECK(r->host.newton_failures() == 0);
    }
  }
  INFO(scenes << " scenes where the change exceeds the bound without the term");
  CHECK(scenes >= 3);  // C4 with the felt at 0.3 and 0.6 L, C6 at 0.3 L; the others stay below
}

// ------------------------------------------------------------------ the damper's fields

// StringKey::invalid_field names "damper" for a key whose damper the step cannot take: a felt
// outside the string (position not in (0, 1)), a width that is negative or not finite, a T60 that is
// not finite and positive, or a felt whose span crosses an end of a string (position -+ half the
// width over the string's length); without a damper its fields are not read. KeyChord and BridgeKey
// take no damper (StringKey's alone does; the piano's are A5's): "damper".
TEST_CASE("Sub-stepping contract: the damper's fields of invalid_field and the assemblies that take none",
          "[substep][contract][validation]") {
  auto field = [](const bdsm::StringKeySpec& s) {
    const char* f = bdsm::StringKey<double>::invalid_field(s);
    return std::string(f != nullptr ? f : "(valid)");
  };
  const bdsm::StringKeySpec base = [] {
    bdsm::StringKeySpec s = bdsm::default_piano_key(60, kFs);
    s.damper = bdsm::default_piano_damper(60);
    return s;
  }();
  REQUIRE(field(base) == "(valid)");
  const double L = bdsm::StringKey<double>::polarized(base, 0, 0).length_m;
  struct Case {
    const char* what;
    void (*set)(bdsm::DamperKeySpec&, double);
  };
  const Case cases[] = {
      {"position 0", [](bdsm::DamperKeySpec& d, double) { d.position = 0.0; }},
      {"position 1", [](bdsm::DamperKeySpec& d, double) { d.position = 1.0; }},
      {"position -0.1", [](bdsm::DamperKeySpec& d, double) { d.position = -0.1; }},
      {"position NaN", [](bdsm::DamperKeySpec& d, double) { d.position = std::nan(""); }},
      {"width -1 mm", [](bdsm::DamperKeySpec& d, double) { d.width_m = -1e-3; }},
      {"width inf",
       [](bdsm::DamperKeySpec& d, double) { d.width_m = std::numeric_limits<double>::infinity(); }},
      {"width NaN", [](bdsm::DamperKeySpec& d, double) { d.width_m = std::nan(""); }},
      {"t60 0", [](bdsm::DamperKeySpec& d, double) { d.t60_s = 0.0; }},
      {"t60 -1", [](bdsm::DamperKeySpec& d, double) { d.t60_s = -1.0; }},
      {"t60 NaN", [](bdsm::DamperKeySpec& d, double) { d.t60_s = std::nan(""); }},
      {"t60 inf", [](bdsm::DamperKeySpec& d, double) { d.t60_s = std::numeric_limits<double>::infinity(); }},
      {"the span over the far end",
       [](bdsm::DamperKeySpec& d, double len) {
         d.position = 0.99;
         d.width_m = 0.03 * len;
       }},
      {"the span over the near end",
       [](bdsm::DamperKeySpec& d, double len) {
         d.position = 0.01;
         d.width_m = 0.03 * len;
       }},
  };
  for (const Case& c : cases) {
    bdsm::StringKeySpec s = base;
    c.set(s.damper, L);
    INFO(c.what);
    CHECK(field(s) == "damper");
    CHECK(bdsm::StringKey<double>::required_bytes(s) == 0);
    bdsm::HeapArena arena(std::size_t{1} << 20);
    auto key = std::make_unique<bdsm::StringKey<double>>();
    CHECK(key->init(arena, s) == bdsm::Status::invalid_argument);
    CHECK(arena.used() == 0);
    s.damper.has_damper = false;  // without a damper its fields are not read
    CHECK(field(s) == "(valid)");
  }
  // The span exactly inside both ends is valid.
  bdsm::StringKeySpec edge = base;
  edge.damper.position = 0.5;
  edge.damper.width_m = 0.9 * L;
  CHECK(field(edge) == "(valid)");
  // KeyChord and BridgeKey refuse a key with a damper.
  bdsm::HeapArena barena(bdsm::StandinBoard::required_bytes(bdsm::default_board_standin()));
  bdsm::StandinBoard sb;
  REQUIRE(sb.init(barena, bdsm::default_board_standin()) == bdsm::Status::ok);
  bdsm::KeyChordSpec chord;
  chord.keys = 2;
  chord.key[0] = bdsm::default_piano_key(60, kFs);
  chord.key[1] = bdsm::default_piano_key(64, kFs);
  REQUIRE(bdsm::KeyChord<double>::invalid_field(chord, sb.description()) == nullptr);
  chord.key[1].damper = bdsm::default_piano_damper(64);
  const char* cf = bdsm::KeyChord<double>::invalid_field(chord, sb.description());
  REQUIRE(cf != nullptr);
  CHECK(std::string(cf) == "damper");
  CHECK(bdsm::KeyChord<double>::required_bytes(chord, sb.description()) == 0);
  bdsm::BridgeKeySpec bk;
  bk.key = bdsm::default_piano_key(60, kFs);
  REQUIRE(bdsm::BridgeKey<double>::invalid_field(bk, sb.description()) == nullptr);
  bk.key.damper = bdsm::default_piano_damper(60);
  const char* bf = bdsm::BridgeKey<double>::invalid_field(bk, sb.description());
  REQUIRE(bf != nullptr);
  CHECK(std::string(bf) == "damper");
}

// ------------------------------------------------------------------ a group's list and its clusters

namespace {

/// h12's board cluster (63c51c1's verification): one 1-mode bank (1 kg, 1 kg/s, 1e6 N/m) with room
/// for another bank, two groups and twice a rig's strings, on an arena of its own so that it can be
/// initialized again (init() after the arena's reset()).
struct Board {
  typename bdsm::Cluster<double>::Capacity cap;
  std::unique_ptr<bdsm::HeapArena> bank_arena;
  std::unique_ptr<bdsm::HeapArena> arena;
  bdsm::ModalBank<double> bank;
  bdsm::Cluster<double> c;

  explicit Board(int strings) {
    cap.banks = 2;  // the bank, and room for one more (a refusal test)
    cap.strings = strings;
    cap.ports = 0;
    cap.junctions = 0;
    cap.contacts = 0;
    cap.terms = 0;
    cap.host_ports = 1;
    cap.substep_groups = 2;
    bank_arena = std::make_unique<bdsm::HeapArena>(bdsm::ModalBank<double>::required_bytes(1, 1) +
                                                   4 * bdsm::Arena::kAlign);
    arena = std::make_unique<bdsm::HeapArena>(bdsm::Cluster<double>::required_bytes(cap) +
                                              8 * bdsm::Arena::kAlign);
    REQUIRE(bank.init(*bank_arena, 1, 1, kFs) == bdsm::Status::ok);
    bdsm::ModeCoeffs bc;
    REQUIRE(bdsm::design_physical_mode(1.0, 1.0, 1e6, kFs, bc) == bdsm::Status::ok);
    bank.set_mode(0, bc);
    bank.set_weight(0, 0, 1.0);
    bank.prepare();
    init();
  }
  /// A fresh cluster on the bank: releases the groups it holds.
  void init() {
    arena->reset();
    REQUIRE(c.init(*arena, cap, kFs) == bdsm::Status::ok);
    REQUIRE(c.add_bank(&bank) == 0);
  }
  /// Attach fast string k of group gi on the bank with the weight 1 / (1 + k): its string index.
  int attach(int gi, int k) { return c.add_substep_string(gi, k, 0, 0, 1.0 / (1 + k)); }
  /// Add group g and attach its fast strings 0 .. n - 1 (reversed: n - 1 .. 0); the group's index.
  int take(bdsm::SubstepGroup<double>& g, int n, bool reversed = false) {
    const int gi = c.add_substep_group(&g);
    REQUIRE(gi >= 0);
    for (int i = 0; i < n; ++i) REQUIRE(attach(gi, reversed ? n - 1 - i : i) >= 0);
    return gi;
  }
};

/// A rig whose host released its group and fast cluster (its init() on an arena of its own), as a
/// key's host does when the key is initialized again: the group is free for a board cluster.
struct Released {
  std::unique_ptr<Rig<double>> x;
  std::unique_ptr<bdsm::HeapArena> host_arena;
  std::unique_ptr<bdsm::HeapArena> group_arena;  // the group's init() again
  int total = 0;                                 // the fast strings' modes
  int dashpot_modes = 0;

  explicit Released(const Shape& s) : x(make_rig<double>(s)) {
    typename bdsm::Cluster<double>::Capacity c0;
    c0.substep_groups = 1;
    host_arena = std::make_unique<bdsm::HeapArena>(bdsm::Cluster<double>::required_bytes(c0) +
                                                   8 * bdsm::Arena::kAlign);
    REQUIRE(x->host.init(*host_arena, c0, kFs) == bdsm::Status::ok);
    REQUIRE(x->group.holder() == nullptr);
    REQUIRE(!x->fast.owned_by_host());
    for (int k = 0; k < x->strings(); ++k) total += x->str[k].bank().modes();
    dashpot_modes = s.dp >= 0 ? total : 0;
    group_arena = std::make_unique<bdsm::HeapArena>(
        bdsm::SubstepGroup<double>::required_bytes(2 * total, s.K, 2 * dashpot_modes) +
        8 * bdsm::Arena::kAlign);
  }
  /// The group's init() again, on `fast` (the rig's own fast cluster, or another, or nullptr), for
  /// `scale` times the rig's modes.
  bdsm::Status init_group(bdsm::SubstepGroup<double>& g, bdsm::Cluster<double>* fast, int scale = 1) {
    group_arena->reset();
    return g.init(*group_arena, fast, x->sh.K, scale * total, scale * dashpot_modes);
  }
};

/// Board clusters a and t, holding the groups of rigs x and y, in lockstep from here: both keys struck
/// at step 10, 1500 steps with the audit. The steps whose state (the rig's strings, group records and
/// held flows, hammer and compressions; the board's bank) or audit differ between the two, and a's
/// worst T3 balance (Rig::step's measure).
struct Lockstep {
  int differ = 0;
  double balance = 0.0;
};
std::vector<double> held_state(Rig<double>& x, const Board& a) {
  std::vector<double> v = x.snapshot();
  v.push_back(a.bank.position(0));
  v.push_back(a.bank.velocity(0));
  return v;
}
Lockstep lockstep(Board& a, Rig<double>& x, Board& t, Rig<double>& y) {
  Lockstep r;
  double prev_gross = 0.0;
  for (int n = 0; n < 1500; ++n) {
    if (n == 10) {
      x.strike(2.0);
      y.strike(2.0);
    }
    const double e0 = a.c.energy();
    a.c.step<true>();
    t.c.step<true>();
    const double e1 = a.c.energy();
    const bdsm::ClusterAudit& au = a.c.last_audit();
    const double err = (e1 - e0) - (au.ext_work - au.dissipated + au.parametric_work);
    const double den =
        std::max({e0, e1, std::fabs(au.ext_work) + au.dissipated, au.gross_work, prev_gross, 1e-30});
    prev_gross = au.gross_work;
    r.balance = std::max(r.balance, std::fabs(err) / den);
    r.differ += same(held_state(x, a), held_state(y, t)) &&
                        same(audit_of(a.c.last_audit()), audit_of(t.c.last_audit()))
                    ? 0
                    : 1;
  }
  return r;
}

/// After a refused prepare(): nothing of the group changed (its list, no holder, its fast cluster
/// not owned) and the refusing cluster is unprepared.
void unchanged(const Released& r, const Board& a, int fast0) {
  CHECK(r.x->group.strings() == r.x->strings());
  CHECK(r.x->group.string(0).fast == fast0);
  CHECK(r.x->group.holder() == nullptr);
  CHECK(!r.x->fast.owned_by_host());
  CHECK(!a.c.prepared());
}

}  // namespace

// The verification of 63c51c1 (its probe h12) found prepare() taking string lists that were no
// longer its own, and crashing on a group whose init() had failed. Each case below is one of h12's
// modes: a StringKey-shaped rig (C6, unison 3, K = 2, damped and not) whose host released its group
// (the host's init()), a board cluster a that adds the group and attaches the fast strings 0 .. 5
// (weights 1 / (1 + k)), and the misconfiguration; prepare() refuses it, changing nothing, and the
// cluster that then holds the group (after a's fresh init() and attach, or another's) renders bit
// for bit as a twin built fresh from the same configuration, with T3.
//
// h12 mode 1: another cluster b adds the free group and attaches its strings 5 .. 0 (unprepared):
// a's list is no longer the group's. a's prepare() refuses; b's takes the group and b renders as its
// twin; a's still refuses (held). Before, a's prepare() took b's list: 2988 of 3000 steps differed
// from a's twin, the board by 0.37 of its peak.
TEST_CASE("Sub-stepping contract: prepare() refuses a list another cluster rebuilt",
          "[substep][contract][list]") {
  for (const bool damped : {true, false}) {
    Shape s;
    s.note = 84;
    s.dp = damped ? 2 : -1;
    Released rx(s), rz(s);
    const int n = rx.x->strings();
    Board a(2 * n), b(2 * n), b2(2 * n);
    (void)a.take(rx.x->group, n);
    (void)b.take(rx.x->group, n, true);
    (void)b2.take(rz.x->group, n, true);
    INFO((damped ? "damped" : "undamped"));
    CHECK(a.c.prepare() == bdsm::Status::invalid_argument);
    unchanged(rx, a, n - 1);
    REQUIRE(b.c.prepare() == bdsm::Status::ok);
    REQUIRE(b2.c.prepare() == bdsm::Status::ok);
    CHECK(rx.x->group.holder() == &b.c);
    CHECK(a.c.prepare() == bdsm::Status::invalid_argument);
    const Lockstep r = lockstep(b, *rx.x, b2, *rz.x);
    INFO("b against its twin: " << r.differ << " steps differ, balance " << r.balance);
    CHECK(r.differ == 0);
    CHECK(r.balance < 1e-11);
  }
}

// h12 modes 2 and 3: the group's init() fails (a null fast cluster) after a attached its strings, or
// after a added it with none attached. a's prepare() refuses the group that is not initialized, its
// add_substep_string refuses it (-1), its energy() and sync_boundaries() leave it alone. The group
// initialized again: a with no strings of it attaches them now; a with its old strings refuses the
// new, empty list until its own init(); then a renders as its twin. Before, prepare() and
// add_substep_string dereferenced the null fast cluster (SEGV).
TEST_CASE("Sub-stepping contract: a group whose init() failed is refused, not dereferenced",
          "[substep][contract][list]") {
  for (const bool attached : {true, false}) {
    for (const bool damped : {true, false}) {
      Shape s;
      s.note = 84;
      s.dp = damped ? 2 : -1;
      Released rx(s), ry(s);
      const int n = rx.x->strings();
      Board a(2 * n), t(2 * n);
      int ga = 0;
      if (attached)
        ga = a.take(rx.x->group, n);
      else
        REQUIRE(a.c.add_substep_group(&rx.x->group) == 0);
      (void)t.take(ry.x->group, n);
      REQUIRE(t.c.prepare() == bdsm::Status::ok);
      INFO((attached ? "attached" : "added") << ", " << (damped ? "damped" : "undamped"));
      CHECK(rx.init_group(rx.x->group, nullptr) == bdsm::Status::invalid_argument);
      CHECK(!rx.x->group.initialized());
      CHECK(a.attach(ga, 0) == -1);
      CHECK(a.c.prepare() == bdsm::Status::invalid_argument);
      CHECK(std::isfinite(a.c.energy()));
      a.c.sync_boundaries();
      CHECK(a.attach(ga, 0) == -1);
      REQUIRE(rx.init_group(rx.x->group, &rx.x->fast) == bdsm::Status::ok);
      if (attached) {
        CHECK(a.c.prepare() == bdsm::Status::invalid_argument);  // a's strings: the list before
        CHECK(rx.x->group.holder() == nullptr);
        a.init();
        (void)a.take(rx.x->group, n);
      } else {
        for (int k = 0; k < n; ++k) REQUIRE(a.attach(ga, k) == k);
      }
      REQUIRE(a.c.prepare() == bdsm::Status::ok);
      const Lockstep r = lockstep(a, *rx.x, t, *ry.x);
      INFO("a against its twin: " << r.differ << " steps differ, balance " << r.balance);
      CHECK(r.differ == 0);
      CHECK(r.balance < 1e-11);
    }
  }
}

// h12 mode 4: the group's init() succeeds again (the same fast cluster) after a attached its
// strings, and a attaches them again: a has two slots per group string, its first ones pointing at
// entries the second now hold. prepare() refuses; a's init() and its strings attached once, it
// renders as its twin. Before, prepare() stepped both sets of slots: 2988 of 3000 steps differed,
// the board by 1.13 of its peak.
TEST_CASE("Sub-stepping contract: prepare() refuses strings attached again after the group's init()",
          "[substep][contract][list]") {
  for (const bool damped : {true, false}) {
    Shape s;
    s.note = 84;
    s.dp = damped ? 2 : -1;
    Released rx(s), ry(s);
    const int n = rx.x->strings();
    Board a(2 * n), t(2 * n);
    const int ga = a.take(rx.x->group, n);
    (void)t.take(ry.x->group, n);
    REQUIRE(t.c.prepare() == bdsm::Status::ok);
    INFO((damped ? "damped" : "undamped"));
    REQUIRE(rx.init_group(rx.x->group, &rx.x->fast) == bdsm::Status::ok);
    CHECK(rx.x->group.strings() == 0);
    for (int k = 0; k < n; ++k) CHECK(a.attach(ga, k) == n + k);
    CHECK(a.c.prepare() == bdsm::Status::invalid_argument);
    unchanged(rx, a, 0);
    a.init();
    (void)a.take(rx.x->group, n);
    REQUIRE(a.c.prepare() == bdsm::Status::ok);
    const Lockstep r = lockstep(a, *rx.x, t, *ry.x);
    INFO("a against its twin: " << r.differ << " steps differ, balance " << r.balance);
    CHECK(r.differ == 0);
    CHECK(r.balance < 1e-11);
  }
}

// h12 mode 5: another cluster b adds the free group twice: its second add_substep_group refuses (the
// group is already b's), and so do its attaches to the group index it did not get. a's prepare()
// refuses b's list; b takes the group and renders as its twin. Before, b's second add emptied the
// list it had attached and b attached the strings again, next to its first slots; a's prepare()
// then took that list: 2988 of 3000 steps differed, the board by 2.1e-2 of its peak.
TEST_CASE("Sub-stepping contract: a cluster adds a group once", "[substep][contract][list]") {
  for (const bool damped : {true, false}) {
    Shape s;
    s.note = 84;
    s.dp = damped ? 2 : -1;
    Released rx(s), rz(s);
    const int n = rx.x->strings();
    Board a(2 * n), b(2 * n), b2(2 * n);
    (void)a.take(rx.x->group, n);
    (void)b.take(rx.x->group, n, true);
    (void)b2.take(rz.x->group, n, true);
    INFO((damped ? "damped" : "undamped"));
    CHECK(b.c.add_substep_group(&rx.x->group) == -1);
    CHECK(b.c.substep_groups() == 1);
    for (int k = 0; k < n; ++k) CHECK(b.attach(1, k) == -1);
    CHECK(rx.x->group.strings() == n);
    CHECK(a.c.prepare() == bdsm::Status::invalid_argument);
    unchanged(rx, a, n - 1);
    REQUIRE(b.c.prepare() == bdsm::Status::ok);
    REQUIRE(b2.c.prepare() == bdsm::Status::ok);
    const Lockstep r = lockstep(b, *rx.x, b2, *rz.x);
    INFO("b against its twin: " << r.differ << " steps differ, balance " << r.balance);
    CHECK(r.differ == 0);
    CHECK(r.balance < 1e-11);
  }
}

// h12 mode 6: a prepares (it holds the group), then adds its held group again and attaches its
// strings again: both refuse (-1), changing nothing; a stays prepared, prepare() again succeeds and a
// renders as its twin. Before, the second add emptied the list of the group a was stepping and the
// strings attached again were stepped next to the first: 2989 of 3000 steps differed, the board by
// 0.77 of its peak.
TEST_CASE("Sub-stepping contract: the holder's add_substep_group of its group refuses",
          "[substep][contract][list]") {
  for (const bool damped : {true, false}) {
    Shape s;
    s.note = 84;
    s.dp = damped ? 2 : -1;
    Released rx(s), ry(s);
    const int n = rx.x->strings();
    Board a(2 * n), t(2 * n);
    (void)a.take(rx.x->group, n);
    (void)t.take(ry.x->group, n);
    REQUIRE(t.c.prepare() == bdsm::Status::ok);
    INFO((damped ? "damped" : "undamped"));
    REQUIRE(a.c.prepare() == bdsm::Status::ok);
    CHECK(rx.x->group.holder() == &a.c);
    CHECK(a.c.add_substep_group(&rx.x->group) == -1);
    for (int k = 0; k < n; ++k) CHECK(a.attach(1, k) == -1);
    for (int k = 0; k < n; ++k) CHECK(a.attach(0, k) == -1);  // each fast string is attached already
    CHECK(rx.x->group.strings() == n);
    CHECK(a.c.prepared());
    REQUIRE(a.c.prepare() == bdsm::Status::ok);
    const Lockstep r = lockstep(a, *rx.x, t, *ry.x);
    INFO("a against its twin: " << r.differ << " steps differ, balance " << r.balance);
    CHECK(r.differ == 0);
    CHECK(r.balance < 1e-11);
  }
}

// h12 mode 7: a second group initialized on the same fast cluster, which a adds and attaches every
// string to: prepare() refuses two groups on one fast cluster, holding neither; a's init() and the
// first group alone, a renders as its twin. Before, prepare() took both, and each step advanced the
// fast cluster twice: 2989 of 3000 steps differed, the board by 0.51 of its peak.
TEST_CASE("Sub-stepping contract: prepare() refuses two groups on one fast cluster",
          "[substep][contract][list]") {
  for (const bool damped : {true, false}) {
    Shape s;
    s.note = 84;
    s.dp = damped ? 2 : -1;
    Released rx(s), ry(s);
    const int n = rx.x->strings();
    Board a(2 * n), t(2 * n);
    (void)a.take(rx.x->group, n);
    (void)t.take(ry.x->group, n);
    REQUIRE(t.c.prepare() == bdsm::Status::ok);
    INFO((damped ? "damped" : "undamped"));
    bdsm::SubstepGroup<double> g2;
    REQUIRE(rx.init_group(g2, &rx.x->fast) == bdsm::Status::ok);
    REQUIRE(a.c.add_substep_group(&g2) == 1);
    for (int k = 0; k < n; ++k) CHECK(a.attach(1, k) == n + k);
    CHECK(a.c.prepare() == bdsm::Status::invalid_argument);
    unchanged(rx, a, 0);
    CHECK(g2.holder() == nullptr);
    CHECK(g2.strings() == n);
    a.init();
    (void)a.take(rx.x->group, n);
    REQUIRE(a.c.prepare() == bdsm::Status::ok);
    const Lockstep r = lockstep(a, *rx.x, t, *ry.x);
    INFO("a against its twin: " << r.differ << " steps differ, balance " << r.balance);
    CHECK(r.differ == 0);
    CHECK(r.balance < 1e-11);
  }
}

// h12 mode 8 and the order inside prepare(): the group's records go onto the host after the group is
// taken (substep_prepare() before the final sync_boundaries()). a's board moves (1e-6 m, 0.1 m/s)
// at its first prepare(): right after it, each group string's host-rate record is on the board
// (u_b = w u, v_b = w v exactly) with its held flow carried to v_b; the twin t, prepared at rest and
// then moved the same way with sync_boundaries(), is a bit for bit, and renders so. With the sync
// moved before the groups are taken, or with no sync in prepare() (the verification's mutants M7 and
// M8), the records stay at rest (off the board by 1e-6 m and 0.1 m/s) and every twin test passes.
TEST_CASE("Sub-stepping contract: prepare() puts the records of the groups it takes on the host",
          "[substep][contract][list]") {
  for (const bool damped : {true, false}) {
    Shape s;
    s.note = 84;
    s.dp = damped ? 2 : -1;
    Released rx(s), ry(s);
    const int n = rx.x->strings();
    Board a(2 * n), t(2 * n);
    (void)a.take(rx.x->group, n);
    (void)t.take(ry.x->group, n);
    INFO((damped ? "damped" : "undamped"));
    a.bank.set_state(0, 1e-6, 0.1);
    REQUIRE(a.c.prepare() == bdsm::Status::ok);
    REQUIRE(t.c.prepare() == bdsm::Status::ok);
    t.bank.set_state(0, 1e-6, 0.1);
    t.c.sync_boundaries();
    int off = 0;
    for (int k = 0; k < n; ++k) {
      const bdsm::SubstepString<double>& st = rx.x->group.string(k);
      const double w = 1.0 / (1 + k);
      off += st.slow.u_b == w * a.bank.port_displacement(0) && st.slow.v_b == w * a.bank.flow_end(0) &&
                     st.vhat == st.slow.v_b
                 ? 0
                 : 1;
    }
    CHECK(off == 0);
    CHECK(same(held_state(*rx.x, a), held_state(*ry.x, t)));
    const Lockstep r = lockstep(a, *rx.x, t, *ry.x);
    INFO("a against its twin: " << r.differ << " steps differ, balance " << r.balance);
    CHECK(r.differ == 0);
    CHECK(r.balance < 1e-11);
  }
}

// A fast side whose step would step one of its parts twice is refused by prepare(), changing
// nothing: the fast cluster holding one string twice (its add_string takes a string again; the attach
// of the string's other index refuses since 74ae2c4's verification, as a list holds a string once), a
// fast string that is also a host-rate string of the host, the hammer that is also a bank of the host,
// a fast string's own bank that is also a bank of the host; with the part once, the host prepares.
// Found by the configuration fuzz (test_substep_fuzz): with the string twice, prepare() took the
// group, whose step advanced the string twice per sub-step, and T3 failed at 2.9e-7; the string's
// bank by the verification of da70bfd (its probe h14: taken, the board diverged to 8e15 of its peak).
// C6, unison 2 (room for a fifth string in the group), K = 2, damped and not.
TEST_CASE("Sub-stepping contract: prepare() refuses a fast part stepped twice", "[substep][contract][list]") {
  for (const bool damped : {true, false}) {
    for (const int how : {0, 1, 2, 3}) {
      Shape s;
      s.note = 84;
      s.unison = 2;
      s.dp = damped ? 2 : -1;
      s.spare = true;
      Released rx(s);
      const int n = rx.x->strings();
      Board a(2 * n + 2);
      INFO((damped ? "damped" : "undamped") << ", case " << how);
      int extra = -1;
      if (how == 0) {  // the fast cluster takes string 0 again, and the group grows by it
        REQUIRE(rx.x->fast.add_string(&rx.x->str[0]) == n);
        REQUIRE(rx.init_group(rx.x->group, &rx.x->fast, 2) == bdsm::Status::ok);
        const int gi = a.take(rx.x->group, n);
        CHECK(a.attach(gi, n) == -1);  // string 0 under its other index: a list holds a string once
        CHECK(rx.x->group.strings() == n);
      } else if (how == 1) {  // string 1 is a host-rate string of the host too
        REQUIRE(a.c.add_string(&rx.x->str[1], 0, 0, 1.0) == 0);
        (void)a.take(rx.x->group, n);
      } else if (how == 2) {  // the hammer is a bank of the host too
        extra = a.c.add_bank(&rx.x->hammer);
        REQUIRE(extra == 1);
        (void)a.take(rx.x->group, n);
      } else {  // fast string 1's bank is a bank of the host too
        extra = a.c.add_bank(&rx.x->str[1].bank());
        REQUIRE(extra == 1);
        (void)a.take(rx.x->group, n);
      }
      const std::vector<double> before = held_state(*rx.x, a);
      CHECK(a.c.prepare() == bdsm::Status::invalid_argument);
      CHECK(rx.x->group.holder() == nullptr);
      CHECK(!rx.x->fast.owned_by_host());
      CHECK(!a.c.prepared());
      CHECK(same(held_state(*rx.x, a), before));
      if (how == 0) continue;  // the fast cluster keeps the string twice until its own init()
      a.init();
      (void)a.take(rx.x->group, n);
      CHECK(a.c.prepare() == bdsm::Status::ok);
    }
  }
}

// The verification of da70bfd (its probe h13) found prepare() taking a list another cluster had built
// with attaches of its own when that cluster's numbering matched (the same fast strings attached in the
// same order on a board cluster laid out alike): substep_check() knew an entry only by values another
// attach reproduces (its host index, record and fast string). An entry records the cluster that made it
// now (SubstepString::by). h13's modes (C6, unison 3, K = 2, damped and not): a takes the released
// group (fast strings 0 .. 5, weights 1 / (1 + k)); then
//   1: b adds the free group and attaches the same strings in the same order (unprepared);
//   2: as 1, then b prepares, the key is struck, b steps 600 and b's init() releases the group;
//   4: the group's init() (the same fast cluster), then b attaches as in 1.
// a's prepare() refuses, changing nothing; a's init() and its strings attached again, a takes the group
// and renders bit for bit, with T3, as t in a twin world that went through the same calls without a's
// (b's twin u there). Before, a's prepare() took b's list in each mode: in mode 2 a stepped b's
// entries, its board 1.6e-5 of the peak off the rule-following path's at every sample.
TEST_CASE("Sub-stepping contract: prepare() refuses a list another cluster built in the same order",
          "[substep][contract][list]") {
  for (const bool damped : {true, false}) {
    for (const int mode : {1, 2, 4}) {
      Shape s;
      s.note = 84;
      s.dp = damped ? 2 : -1;
      Released rx(s), ry(s);
      const int n = rx.x->strings();
      Board a(2 * n), b(2 * n), t(2 * n), u(2 * n);
      INFO((damped ? "damped" : "undamped") << ", mode " << mode);
      (void)a.take(rx.x->group, n);
      for (Released* r : {&rx, &ry}) {  // the same calls in both worlds: b in x's, u in y's
        Board& o = r == &rx ? b : u;
        if (mode == 4) REQUIRE(r->init_group(r->x->group, &r->x->fast) == bdsm::Status::ok);
        (void)o.take(r->x->group, n);
        if (mode != 2) continue;
        REQUIRE(o.c.prepare() == bdsm::Status::ok);
        r->x->strike(2.0);
        for (int k = 0; k < 600; ++k) o.c.step<true>();
        o.init();
        REQUIRE(r->x->group.holder() == nullptr);
      }
      CHECK(a.c.prepare() == bdsm::Status::invalid_argument);
      unchanged(rx, a, 0);
      a.init();
      (void)a.take(rx.x->group, n);
      (void)t.take(ry.x->group, n);
      REQUIRE(a.c.prepare() == bdsm::Status::ok);
      REQUIRE(t.c.prepare() == bdsm::Status::ok);
      const Lockstep r = lockstep(a, *rx.x, t, *ry.x);
      INFO("a against its twin: " << r.differ << " steps differ, balance " << r.balance);
      CHECK(r.differ == 0);
      CHECK(r.balance < 1e-11);
    }
  }
}

namespace {

/// Rig x's host initialized again on `arena` and built from the same parts, nothing physical changed:
/// the board; at the host rate (K = 0) the hammer, the strings and their contacts (each unison's two
/// strings, then its contact; the compressions kept), sub-stepped the group and its fast strings; the
/// strings in the same or the reverse order. Then prepare(). The rig's string and contact indices follow.
bdsm::Status build_host_again(Rig<double>& x, bdsm::HeapArena& arena, bool reverse) {
  const int K = x.sh.K;
  const int U = x.sh.unison;
  const double wh = std::sqrt(x.spec.horizontal_admittance_factor);
  const double theta = bdsm::hammer_tilt_rad(x.spec.hammer.horizontal_fraction);
  double d[3] = {};
  if (K == 0)
    for (int i = 0; i < U; ++i) d[i] = x.host.contact_state(x.con[i]).compression;
  arena.reset();
  if (x.host.init(arena, x.hcap, kFs) != bdsm::Status::ok || x.host.add_bank(&x.board) != 0)
    return bdsm::Status::invalid_argument;
  const int g = K > 0 ? x.host.add_substep_group(&x.group) : -1;
  const int ph = K > 0 ? -1 : x.host.bank_port(x.host.add_bank(&x.hammer), 0);
  for (int j = 0; j < U; ++j) {
    const int i = reverse ? U - 1 - j : j;
    for (int p = 0; p < 2; ++p) {
      const int k = 2 * i + (reverse ? 1 - p : p);
      const double w = k % 2 == 0 ? 1.0 : wh;
      x.outer[k] = K > 0 ? x.host.add_substep_string(g, k, 0, 0, w) : x.host.add_string(&x.str[k], 0, 0, w);
      if (x.outer[k] < 0) return bdsm::Status::invalid_argument;
    }
    if (K > 0) continue;
    const bdsm::Term row[3] = {{ph, 1.0},
                               {x.host.string_port(x.outer[2 * i], x.sh.hp), -std::cos(theta)},
                               {x.host.string_port(x.outer[2 * i + 1], x.sh.hp), -std::sin(theta)}};
    x.con[i] = x.host.add_contact(row, x.spec.hammer.felt_law());
    if (x.con[i] < 0) return bdsm::Status::invalid_argument;
  }
  const bdsm::Status st = x.host.prepare();
  if (K == 0)
    for (int i = 0; i < U; ++i) x.host.set_contact_compression(x.con[i], d[i]);
  return st;
}

}  // namespace

// The verification of da70bfd (its probe h22) found a key's host built again while the key rang (its
// init() on a fresh arena, the same parts attached again, prepare(): nothing physical changed) moving
// every string: each attach started its entry at rest, so the modes, held relative to the held flow,
// were taken relative to 0 and each mode jumped by c_n (v_b - vhat). A string's held state is the
// string's now (substep.hpp): the strings attached again take theirs, in any order. A rig (C6, unison 2,
// damped and not, at K = 1, 2 and 4) struck at step 10, its host built again at step 300 with the group's
// strings attached in the same or the reverse order, against an untouched twin over 3000 steps: the
// board within 1e-14 of its peak and the strings' modal velocities within 1e-13 (measured: at most
// 9.7e-16 and 9.7e-15, the rounding of the prepare() that builds the tables again), T3 within 1e-11
// at every step; as the host-rate key (K = 0) built again from its board, hammer, strings and
// contacts (4.3e-16 and 3.3e-15), and the K = 1 key stays with it to 1e-12 of the board's peak
// (ADR-0002's K = 1 identity; 8.2e-14). Before, the board departed by 1.2e-4 to 2.2e-4 of its peak,
// the strings by 3.2e-4 to 1.3e-3, and the K = 1 key left the host-rate key by as much.
TEST_CASE("Sub-stepping contract: a host built again while its key rings steps on as before",
          "[substep][contract][list]") {
  double worst_board = 0.0;
  double worst_strings = 0.0;
  double worst_k1 = 0.0;
  double worst_t3 = 0.0;
  for (const bool damped : {false, true}) {
    for (const bool reverse : {false, true}) {
      std::vector<double> flow[2];  // the board's flow at K = 0 and K = 1, both built again
      for (const int K : {0, 1, 2, 4}) {
        Shape s;
        s.note = 84;
        s.unison = 2;
        s.K = K;
        s.dp = damped ? 2 : -1;
        auto x = make_rig<double>(s);
        auto y = make_rig<double>(s);
        bdsm::HeapArena again(bdsm::Cluster<double>::required_bytes(x->hcap) + 8 * bdsm::Arena::kAlign);
        double peak = 0.0;
        double dev = 0.0;
        double t3 = 0.0;
        for (int n = 0; n < 3000; ++n) {
          if (n == 10) {
            x->strike(2.0);
            y->strike(2.0);
          }
          if (n == 300) REQUIRE(build_host_again(*x, again, reverse) == bdsm::Status::ok);
          t3 = std::max(t3, x->step<true>());
          (void)y->step<false>();
          const double fa = x->board.flow_end(0);
          const double fb = y->board.flow_end(0);
          peak = std::max(peak, std::fabs(fb));
          dev = std::max(dev, std::fabs(fa - fb));
          if (K <= 1) flow[K].push_back(fa);
        }
        double num = 0.0;
        double den = 0.0;
        for (int k = 0; k < x->strings(); ++k)
          for (int m = 0; m < x->str[k].bank().modes(); ++m) {
            const double vy = y->str[k].bank().velocity(m);
            const double dv = x->str[k].bank().velocity(m) - vy;
            num += dv * dv;
            den += vy * vy;
          }
        const double strings = std::sqrt(num / std::max(den, 1e-300));
        INFO((damped ? "damped" : "undamped")
             << (reverse ? ", reverse" : ", same order") << ", K " << K << ": board " << dev / peak
             << " of its peak " << peak << ", strings " << strings << ", T3 " << t3);
        CHECK(dev <= 1e-14 * peak);
        CHECK(strings <= 1e-13);
        CHECK(t3 < 1e-11);
        CHECK(x->host.newton_failures() == 0);
        worst_board = std::max(worst_board, dev / peak);
        worst_strings = std::max(worst_strings, strings);
        worst_t3 = std::max(worst_t3, t3);
      }
      double peak = 0.0;
      double dev = 0.0;
      for (std::size_t i = 0; i < flow[0].size(); ++i) {
        peak = std::max(peak, std::fabs(flow[0][i]));
        dev = std::max(dev, std::fabs(flow[1][i] - flow[0][i]));
      }
      INFO((damped ? "damped" : "undamped") << (reverse ? ", reverse" : ", same order") << ": K = 1 against "
                                            << "the host-rate key, both built again: " << dev / peak);
      CHECK(dev <= 1e-12 * peak);
      worst_k1 = std::max(worst_k1, dev / peak);
    }
  }
  INFO("worst: board " << worst_board << ", strings " << worst_strings << ", K = 1 " << worst_k1 << ", T3 "
                       << worst_t3);
  CHECK(worst_board <= 1e-14);
}

// Mutant N10 of the verification of da70bfd (substep_check() without its refusal of a fast cluster
// another host holds) passed every test but fuzz-full. A second group initialized on the fast cluster b
// holds through its group (the group's init() is allowed: it is free), added by a with every fast
// string attached: a's prepare() refuses, changing nothing, and b keeps stepping its group bit for bit
// as a twin's, with T3 (h19: under N10, a took b's fast cluster and b's board departed from its twin
// in 1999 of 2100 samples). C6, unison 3, K = 2, damped and not.
TEST_CASE("Sub-stepping contract: prepare() refuses a group on a fast cluster another host holds",
          "[substep][contract][list]") {
  for (const bool damped : {true, false}) {
    Shape s;
    s.note = 84;
    s.dp = damped ? 2 : -1;
    Released rx(s), ry(s);
    const int n = rx.x->strings();
    bdsm::SubstepGroup<double> second;
    Board a(2 * n), b(2 * n), t(2 * n);
    INFO((damped ? "damped" : "undamped"));
    (void)b.take(rx.x->group, n);
    (void)t.take(ry.x->group, n);
    REQUIRE(b.c.prepare() == bdsm::Status::ok);
    REQUIRE(t.c.prepare() == bdsm::Status::ok);
    REQUIRE(rx.init_group(second, &rx.x->fast) == bdsm::Status::ok);
    (void)a.take(second, n);
    CHECK(a.c.prepare() == bdsm::Status::invalid_argument);
    CHECK(!a.c.prepared());
    CHECK(second.holder() == nullptr);
    CHECK(rx.x->group.holder() == &b.c);
    CHECK(rx.x->fast.owned_by_host());
    const Lockstep r = lockstep(b, *rx.x, t, *ry.x);
    INFO("b against its twin: " << r.differ << " steps differ, balance " << r.balance);
    CHECK(r.differ == 0);
    CHECK(r.balance < 1e-11);
  }
}

// Mutant N13 of the verification of da70bfd (substep_shared() without its loop over the other groups'
// fast parts) passed every test, fuzz-full included: two groups whose fast clusters share a part, added
// to one host. z's fast cluster is built again on x's hammer (case 1) or with x's fast string 0 (case 2),
// z's group initialized again on it; a adds both groups and attaches every fast string of each: its
// prepare() refuses, changing nothing; with z's own parts (case 0) it prepares. Under N13 both cases
// were taken, T3 3.9e-2 and 3.0e-2 (h20). C6, unison 1, K = 2.
TEST_CASE("Sub-stepping contract: prepare() refuses two groups that share a fast part",
          "[substep][contract][list]") {
  for (const int how : {1, 2, 0}) {
    Shape s;
    s.note = 84;
    s.unison = 1;
    s.dp = -1;
    Released rx(s), rz(s);
    Rig<double>& x = *rx.x;
    Rig<double>& z = *rz.x;
    INFO("case " << how);
    bdsm::HeapArena fa(bdsm::Cluster<double>::required_bytes(z.fast_capacity()) + 8 * bdsm::Arena::kAlign);
    REQUIRE(z.fast.init(fa, z.fast_capacity(), s.K * kFs) == bdsm::Status::ok);
    const int ph = z.fast.bank_port(z.fast.add_bank(how == 1 ? &x.hammer : &z.hammer), 0);
    const int sv = z.fast.add_string(how == 2 ? &x.str[0] : &z.str[0]);
    const int sh = z.fast.add_string(&z.str[1]);
    const double theta = bdsm::hammer_tilt_rad(z.spec.hammer.horizontal_fraction);
    const bdsm::Term row[3] = {{ph, 1.0},
                               {z.fast.string_port(sv, s.hp), -std::cos(theta)},
                               {z.fast.string_port(sh, s.hp), -std::sin(theta)}};
    REQUIRE(z.fast.add_contact(row, z.spec.hammer.felt_law()) == 0);
    REQUIRE(rz.init_group(z.group, &z.fast) == bdsm::Status::ok);
    Board a(8);
    const int g1 = a.c.add_substep_group(&x.group);
    const int g2 = a.c.add_substep_group(&z.group);
    REQUIRE(g1 == 0);
    REQUIRE(g2 == 1);
    for (int k = 0; k < 2; ++k) {
      REQUIRE(a.attach(g1, k) >= 0);
      REQUIRE(a.attach(g2, k) >= 0);
    }
    if (how == 0) {
      CHECK(a.c.prepare() == bdsm::Status::ok);
      continue;
    }
    CHECK(a.c.prepare() == bdsm::Status::invalid_argument);
    CHECK(!a.c.prepared());
    CHECK(x.group.holder() == nullptr);
    CHECK(z.group.holder() == nullptr);
    CHECK(!x.fast.owned_by_host());
    CHECK(!z.fast.owned_by_host());
  }
}

// The held states of a group's strings when the fast cluster changes its strings: a group (C6, unison
// 3, K = 2, undamped) taken by a, struck and stepped 300, released by a's init(); its fast cluster built
// again (its init() on an arena of its own) with strings 0 .. 4 and a new string q in place of 5 (5's
// physics), the hammer and the felt contacts as before; b adds the group and attaches the fast strings
// 0 .. 5 in the reverse order. Strings 0 .. 4 take their held states, bit for bit; q, new to the group,
// starts at rest in the entry string 5 left (all six entries carry a string by then: the one whose
// string the fast cluster no longer holds), nothing of 5's held state; b prepares and steps 300 with
// T3. With q's entry not cleared, q took string 5's held flow (a mutant of this round's).
TEST_CASE("Sub-stepping contract: a string new to the group starts at rest in a released entry",
          "[substep][contract][list]") {
  Shape s;
  s.note = 84;
  s.dp = -1;
  Released rx(s);
  Rig<double>& x = *rx.x;
  const int n = x.strings();
  Board a(2 * n), b(2 * n);
  (void)a.take(x.group, n);
  REQUIRE(a.c.prepare() == bdsm::Status::ok);
  x.strike(2.0);
  for (int k = 0; k < 300; ++k) a.c.step<true>();
  a.init();
  REQUIRE(x.group.holder() == nullptr);
  std::vector<double> held[6];  // each string's held state: vhat, vhat_prev, the record's u_b and v_b
  for (int k = 0; k < n; ++k) {
    const bdsm::SubstepString<double>& e = x.group.string(k);
    REQUIRE(e.key == &x.str[k]);
    held[k] = {e.vhat, e.vhat_prev, e.slow.u_b, e.slow.v_b};
    CHECK(e.vhat != 0.0);
  }
  // The fast cluster again, q in place of string 5.
  const double fsf = s.K * kFs;
  const bdsm::StringPhysics p5 = x.polar(5);
  bdsm::HeapArena fa(bdsm::Cluster<double>::required_bytes(x.fast_capacity()) +
                     bdsm::CBString<double>::required_bytes(bdsm::string_mode_count(p5, kFs), s.P) +
                     16 * bdsm::Arena::kAlign);
  bdsm::CBString<double> q;
  REQUIRE(q.init(fa, bdsm::string_mode_count(p5, kFs), s.P, fsf) == bdsm::Status::ok);
  REQUIRE(bdsm::configure_cb_string(q, p5, std::span<const double>(x.pos, static_cast<std::size_t>(s.P))) ==
          bdsm::Status::ok);
  REQUIRE(x.fast.init(fa, x.fast_capacity(), fsf) == bdsm::Status::ok);
  const double theta = bdsm::hammer_tilt_rad(x.spec.hammer.horizontal_fraction);
  const int ph = x.fast.bank_port(x.fast.add_bank(&x.hammer), 0);
  for (int i = 0; i < s.unison; ++i) {
    const int sv = x.fast.add_string(&x.str[2 * i]);
    const int sh = x.fast.add_string(i == 2 ? &q : &x.str[2 * i + 1]);
    const bdsm::Term row[3] = {{ph, 1.0},
                               {x.fast.string_port(sv, s.hp), -std::cos(theta)},
                               {x.fast.string_port(sh, s.hp), -std::sin(theta)}};
    REQUIRE(x.fast.add_contact(row, x.spec.hammer.felt_law()) == i);
    x.fast.set_contact_compression(i, -x.spec.hammer.catch_distance_m);
  }
  (void)b.take(x.group, n, true);
  int carried = 0;
  for (int k = 0; k < n; ++k) {
    const bdsm::SubstepString<double>& e = x.group.string(k);
    const int f = n - 1 - k;  // attached in the reverse order
    const std::vector<double> got = {e.vhat, e.vhat_prev, e.slow.u_b, e.slow.v_b};
    if (f < 5) {
      CHECK(e.key == &x.str[f]);
      carried += same(got, held[f]) ? 1 : 0;
    } else {
      CHECK(e.key == &q);
      CHECK(same(got, std::vector<double>(4, 0.0)));
    }
  }
  CHECK(carried == 5);
  REQUIRE(b.c.prepare() == bdsm::Status::ok);
  double t3 = 0.0;
  double prev_gross = 0.0;
  for (int k = 0; k < 300; ++k) {
    const double e0 = b.c.energy();
    b.c.step<true>();
    const double e1 = b.c.energy();
    const bdsm::ClusterAudit& au = b.c.last_audit();
    const double err = (e1 - e0) - (au.ext_work - au.dissipated + au.parametric_work);
    t3 = std::max(t3, std::fabs(err) / std::max({e0, e1, std::fabs(au.ext_work) + au.dissipated,
                                                 au.gross_work, prev_gross, 1e-30}));
    prev_gross = au.gross_work;
  }
  CHECK(t3 < 1e-11);
}

namespace {

/// A group's entries, past the list's end too (copies).
std::vector<bdsm::SubstepString<double>> entries_of(const bdsm::SubstepGroup<double>& g) {
  std::vector<bdsm::SubstepString<double>> v;
  for (int k = 0; k < bdsm::SubstepGroup<double>::kMaxStrings; ++k) v.push_back(g.string(k));
  return v;
}
/// An entry's held state: vhat, vhat_prev, vrun and the host-rate record's u_b, v_b and v_b_now.
std::vector<double> held_of(const bdsm::SubstepString<double>& e) {
  return {e.vhat, e.vhat_prev, e.vrun, e.slow.u_b, e.slow.v_b, e.slow.v_b_now};
}
/// Two copies of a group's entries alike: each entry's string, cluster, indices and held state, bit
/// for bit.
bool same_entries(const std::vector<bdsm::SubstepString<double>>& a,
                  const std::vector<bdsm::SubstepString<double>>& b) {
  if (a.size() != b.size()) return false;
  for (std::size_t k = 0; k < a.size(); ++k)
    if (a[k].key != b[k].key || a[k].by != b[k].by || a[k].fast != b[k].fast || a[k].outer != b[k].outer ||
        !same(held_of(a[k]), held_of(b[k])))
      return false;
  return true;
}

/// A rig whose host released its group (Released) and a board cluster that takes the group, with
/// what the rig's fast cluster needs to be built again: an arena of its own, the hammer's contact
/// compressions as the board let the group go, and five strings of no rig (W1 .. W5, the rig's string
/// 0 again: a fast cluster past kMaxStrings strings).
struct Rebuilt {
  Released r;
  Board a;
  std::unique_ptr<bdsm::HeapArena> fast_arena;
  std::unique_ptr<bdsm::HeapArena> spare_arena;
  bdsm::CBString<double> spare[5];
  double d[3] = {};

  explicit Rebuilt(const Shape& s) : r(s), a(2 * r.x->strings() + 2) {
    Rig<double>& x = *r.x;
    const bdsm::StringPhysics p = x.polar(0);
    const int modes = bdsm::string_mode_count(p, kFs);
    fast_arena = std::make_unique<bdsm::HeapArena>(bdsm::Cluster<double>::required_bytes(capacity(8)) +
                                                   8 * bdsm::Arena::kAlign);
    spare_arena = std::make_unique<bdsm::HeapArena>(
        5 * (bdsm::CBString<double>::required_bytes(modes, s.P) + 4 * bdsm::Arena::kAlign));
    for (bdsm::CBString<double>& q : spare) {
      REQUIRE(q.init(*spare_arena, modes, s.P, s.K * kFs) == bdsm::Status::ok);
      REQUIRE(bdsm::configure_cb_string(
                  q, p, std::span<const double>(x.pos, static_cast<std::size_t>(s.P))) == bdsm::Status::ok);
    }
  }
  [[nodiscard]] bdsm::Cluster<double>::Capacity capacity(int strings) const {
    const int U = r.x->sh.unison;
    bdsm::Cluster<double>::Capacity fc;
    fc.banks = 1;
    fc.strings = strings;
    fc.ports = 1 + 2 * U;
    fc.junctions = 0;
    fc.contacts = U;
    fc.terms = 3 * U;
    fc.host_ports = 0;
    fc.substep_groups = 0;
    return fc;
  }
  /// The board's init(), which releases the group; the contacts' compressions kept for fast().
  void release() {
    for (int i = 0; i < r.x->sh.unison; ++i) d[i] = r.x->fast.contact_state(r.x->con[i]).compression;
    a.init();
  }
  /// The fast cluster initialized again with these strings in this order (a string twice allowed):
  /// the hammer first, each unison's contact on the first indices of its two strings, at its kept
  /// compression (the hammer flies free of the strings by then: no force history to keep).
  void fast(const std::vector<bdsm::CBString<double>*>& order) {
    Rig<double>& x = *r.x;
    fast_arena->reset();
    REQUIRE(x.fast.init(*fast_arena, capacity(static_cast<int>(order.size())), x.sh.K * kFs) ==
            bdsm::Status::ok);
    const int ph = x.fast.bank_port(x.fast.add_bank(&x.hammer), 0);
    int at[6] = {-1, -1, -1, -1, -1, -1};
    for (bdsm::CBString<double>* q : order) {
      const int i = x.fast.add_string(q);
      REQUIRE(i >= 0);
      for (int k = 0; k < x.strings(); ++k)
        if (q == &x.str[k] && at[k] < 0) at[k] = i;
    }
    const double theta = bdsm::hammer_tilt_rad(x.spec.hammer.horizontal_fraction);
    for (int i = 0; i < x.sh.unison; ++i) {
      const bdsm::Term row[3] = {{ph, 1.0},
                                 {x.fast.string_port(at[2 * i], x.sh.hp), -std::cos(theta)},
                                 {x.fast.string_port(at[2 * i + 1], x.sh.hp), -std::sin(theta)}};
      REQUIRE(x.fast.add_contact(row, x.spec.hammer.felt_law()) == x.con[i]);
      x.fast.set_contact_compression(x.con[i], d[i]);
    }
  }
  /// The fast cluster as the rig's: its strings in order.
  void fast_as_built() {
    std::vector<bdsm::CBString<double>*> order;
    for (int k = 0; k < r.x->strings(); ++k) order.push_back(&r.x->str[k]);
    fast(order);
  }
  /// The board's init() and the rig's fast cluster again; the board takes the group with its strings
  /// attached in order or reversed, each entry then holding its string's held state of `released`
  /// (the list as the board first let the group go) bit for bit; prepare().
  void rebuild(bool reversed, const std::vector<bdsm::SubstepString<double>>& released) {
    const int n = r.x->strings();
    a.init();
    fast_as_built();
    REQUIRE(a.take(r.x->group, n, reversed) == 0);
    for (int e = 0; e < n; ++e) {
      const bdsm::SubstepString<double>& got = r.x->group.string(e);
      const bdsm::SubstepString<double>* own = nullptr;
      for (int k = 0; k < n; ++k)
        if (released[static_cast<std::size_t>(k)].key == got.key)
          own = &released[static_cast<std::size_t>(k)];
      REQUIRE(own != nullptr);
      CHECK(own->vhat != 0.0);
      CHECK(same(held_of(got), held_of(*own)));
    }
    REQUIRE(a.c.prepare() == bdsm::Status::ok);
  }
};

/// Boards x, y and z take their released groups and prepare; the keys are struck at step 5 and step
/// 600 times.
void ring(Rebuilt& x, Rebuilt& y, Rebuilt& z) {
  for (Rebuilt* w : {&x, &y, &z}) {
    REQUIRE(w->a.take(w->r.x->group, w->r.x->strings()) == 0);
    REQUIRE(w->a.c.prepare() == bdsm::Status::ok);
  }
  for (int n = 0; n < 600; ++n)
    for (Rebuilt* w : {&x, &y, &z}) {
      if (n == 5) w->r.x->strike(2.0);
      w->a.c.step<true>();
    }
}

/// Boards x, y and z stepped together from here: the steps whose state (Lockstep's) or audit differ
/// between x and y, x's worst T3 balance, and y against z: the board's largest flow departure over
/// its peak, and the strings' modal velocities at the end (relative RMS).
struct Three {
  int differ = 0;
  double t3 = 0.0;
  double board = 0.0;
  double strings = 0.0;
};
Three three(Rebuilt& x, Rebuilt& y, Rebuilt& z, int steps) {
  Three r;
  double prev_gross = 0.0;
  double peak = 0.0;
  double dev = 0.0;
  for (int n = 0; n < steps; ++n) {
    const double e0 = x.a.c.energy();
    x.a.c.step<true>();
    y.a.c.step<true>();
    z.a.c.step<true>();
    const double e1 = x.a.c.energy();
    const bdsm::ClusterAudit& au = x.a.c.last_audit();
    const double err = (e1 - e0) - (au.ext_work - au.dissipated + au.parametric_work);
    const double den =
        std::max({e0, e1, std::fabs(au.ext_work) + au.dissipated, au.gross_work, prev_gross, 1e-30});
    prev_gross = au.gross_work;
    r.t3 = std::max(r.t3, std::fabs(err) / den);
    r.differ += same(held_state(*x.r.x, x.a), held_state(*y.r.x, y.a)) &&
                        same(audit_of(x.a.c.last_audit()), audit_of(y.a.c.last_audit()))
                    ? 0
                    : 1;
    peak = std::max(peak, std::fabs(z.a.bank.velocity(0)));
    dev = std::max(dev, std::fabs(y.a.bank.velocity(0) - z.a.bank.velocity(0)));
  }
  r.board = dev / std::max(peak, 1e-300);
  double num = 0.0;
  double den = 0.0;
  for (int k = 0; k < z.r.x->strings(); ++k)
    for (int m = 0; m < z.r.x->str[k].bank().modes(); ++m) {
      const double vz = z.r.x->str[k].bank().velocity(m);
      const double dv = y.r.x->str[k].bank().velocity(m) - vz;
      num += dv * dv;
      den += vz * vz;
    }
  r.strings = std::sqrt(num / std::max(den, 1e-300));
  return r;
}

}  // namespace

// The verification of 74ae2c4 (its probe h23) found add_substep_string accepting a string the list
// already held under another fast index: a fast cluster that holds the string twice (add_string takes
// a part twice), or one whose init() numbered its strings anew after the first attach. prepare()
// refused that list, but both of the string's entries stayed past the list's end when it was emptied;
// another string's attach then moved the string's own entry behind the copy, and the string's next
// attach took the copy (at rest): a host built again later took a valid list and stepped the string
// from rest, the board 9.7e-7 to 7.6e-6 of its peak off, the strings 2.4e-6 to 5.9e-5, the K = 1
// identity broken by 1.1e-6. A list holds a string once now: such an attach is refused, changing
// nothing (a list that holds a string twice is never prepared). C6, unison 1 (strings v and h), K = 1,
// 2 and 4, damped and not: a board takes the released group, the key is struck at step 5 and steps
// 600; the board's init(); the fast cluster built again holding v twice (route 0: v, h, v), or as
// before and then numbered anew after the board's first attach (route 1: h, v); the board adds the
// group, attaches v (fast 0), then v under its other index: refused, changing nothing; prepare()
// refuses; the board's init(), the fast cluster as the rig's, v and h attached in either order: each
// entry holds its own string's held state bit for bit, and the board steps 2000 bit for bit as a
// twin's that made the same calls but the refused attach, and as an untouched twin's to 1e-14 of its
// peak (the strings' modal velocities to 1e-12), with T3 (measured: undamped and at K = 1 bit for
// bit; damped at K = 2 and 4 the board 5.7e-16 and 8.5e-16, the strings 1.2e-14 and 7.6e-14, the
// rounding of the prepare() that builds the fast side's tables again; T3 2.9e-16 at worst). Against
// 74ae2c4's core all 24 configurations fail: the attach returned 1, and with h attached first the
// string v took the copy, its board departing from the twin's at every step.
TEST_CASE("Sub-stepping contract: an attach of a string the list holds under another index is refused",
          "[substep][contract][list]") {
  double worst_board = 0.0;
  double worst_strings = 0.0;
  double worst_t3 = 0.0;
  for (const bool damped : {false, true}) {
    for (const int K : {1, 2, 4}) {
      for (const int route : {0, 1}) {
        for (const bool reversed : {false, true}) {
          Shape s;
          s.note = 84;
          s.unison = 1;
          s.K = K;
          s.dp = damped ? 2 : -1;
          INFO((damped ? "damped" : "undamped")
               << ", K " << K << ", route " << route << (reversed ? ", h then v" : ", v then h"));
          Rebuilt x(s);  // the refused attach
          Rebuilt y(s);  // the same calls but that attach
          Rebuilt z(s);  // never built again
          ring(x, y, z);
          for (Rebuilt* w : {&x, &y}) {
            Rig<double>& k = *w->r.x;
            bdsm::CBString<double>* const v = &k.str[0];
            bdsm::CBString<double>* const h = &k.str[1];
            w->release();
            const std::vector<bdsm::SubstepString<double>> released = entries_of(k.group);
            if (route == 0)
              w->fast({v, h, v});
            else
              w->fast({v, h});
            const int gi = w->a.c.add_substep_group(&k.group);
            REQUIRE(gi == 0);
            REQUIRE(w->a.attach(gi, 0) == 0);
            if (route == 1) w->fast({h, v});  // numbered anew while the group is free: v is fast 1
            if (w == &x) {
              const std::vector<bdsm::SubstepString<double>> before = entries_of(k.group);
              CHECK(w->a.attach(gi, route == 0 ? 2 : 1) == -1);
              CHECK(k.group.strings() == 1);
              CHECK(same_entries(entries_of(k.group), before));
            }
            CHECK(w->a.c.prepare() == bdsm::Status::invalid_argument);
            CHECK(k.group.holder() == nullptr);
            w->rebuild(reversed, released);
          }
          const Three t = three(x, y, z, 2000);
          INFO("x against y: " << t.differ << " steps differ; y against z: board " << t.board << ", strings "
                               << t.strings << "; T3 " << t.t3);
          CHECK(t.differ == 0);
          CHECK(t.board <= 1e-14);
          CHECK(t.strings <= 1e-12);
          CHECK(t.t3 < 1e-11);
          CHECK(x.a.c.newton_failures() == 0);
          worst_board = std::max(worst_board, t.board);
          worst_strings = std::max(worst_strings, t.strings);
          worst_t3 = std::max(worst_t3, t.t3);
        }
      }
    }
  }
  INFO("worst against the untouched twin: board " << worst_board << ", strings " << worst_strings << "; T3 "
                                                  << worst_t3);
  CHECK(worst_board <= 1e-14);
}

// The verification of 74ae2c4 (its probe h24) found add_substep_string overwriting the held state of a
// string the fast cluster still held: when every entry past the list's end was the entry of such a
// string (the fast cluster then holding more than kMaxStrings strings, so that no list of it can be
// prepared), a string new to the group took the end's entry, and that string's held state was lost for
// good; once the fast cluster held its own strings again, a host built again took the valid list and
// stepped the string from rest (the board 9.9e-7 to 3.9e-6 of its peak off, the strings 2.4e-6 to
// 4.6e-6). Such an attach is refused now, changing nothing. C6, unison 1 (strings v and h), K = 1, 2
// and 4, damped and not: as the case above, the fast cluster built again with v, h and five strings of
// no rig (W1 .. W5); the board attaches W1 .. W4 (the four entries no string had), then W5: refused,
// changing nothing (the two left are v's and h's); prepare() refuses; the board's init(), the fast
// cluster as the rig's, v and h attached in either order: their own held states bit for bit, the board
// bit for bit as the twin's without W5's attach, and the untouched twin's as in the case above (the
// same numbers), with T3. Against 74ae2c4's core all 12 configurations fail: W5's attach returned 4
// and took v's entry, and v then stepped from rest, its board departing from the twin's at every step.
TEST_CASE(
    "Sub-stepping contract: an attach that needs the entry of a string the fast cluster holds is refused",
    "[substep][contract][list]") {
  double worst_board = 0.0;
  double worst_strings = 0.0;
  for (const bool damped : {false, true}) {
    for (const int K : {1, 2, 4}) {
      for (const bool reversed : {false, true}) {
        Shape s;
        s.note = 84;
        s.unison = 1;
        s.K = K;
        s.dp = damped ? 2 : -1;
        INFO((damped ? "damped" : "undamped") << ", K " << K << (reversed ? ", h then v" : ", v then h"));
        Rebuilt x(s);  // W5's attach, refused
        Rebuilt y(s);  // the same calls but that attach
        Rebuilt z(s);  // never built again
        ring(x, y, z);
        for (Rebuilt* w : {&x, &y}) {
          Rig<double>& k = *w->r.x;
          w->release();
          const std::vector<bdsm::SubstepString<double>> released = entries_of(k.group);
          w->fast(
              {&k.str[0], &k.str[1], &w->spare[0], &w->spare[1], &w->spare[2], &w->spare[3], &w->spare[4]});
          const int gi = w->a.c.add_substep_group(&k.group);
          REQUIRE(gi == 0);
          for (int i = 0; i < 4; ++i) REQUIRE(w->a.attach(gi, 2 + i) == i);  // W1 .. W4
          if (w == &x) {
            const std::vector<bdsm::SubstepString<double>> before = entries_of(k.group);
            CHECK(w->a.attach(gi, 6) == -1);  // W5
            CHECK(k.group.strings() == 4);
            CHECK(same_entries(entries_of(k.group), before));
          }
          CHECK(w->a.c.prepare() == bdsm::Status::invalid_argument);
          CHECK(k.group.holder() == nullptr);
          w->rebuild(reversed, released);
        }
        const Three t = three(x, y, z, 2000);
        INFO("x against y: " << t.differ << " steps differ; y against z: board " << t.board << ", strings "
                             << t.strings << "; T3 " << t.t3);
        CHECK(t.differ == 0);
        CHECK(t.board <= 1e-14);
        CHECK(t.strings <= 1e-12);
        CHECK(t.t3 < 1e-11);
        CHECK(x.a.c.newton_failures() == 0);
        worst_board = std::max(worst_board, t.board);
        worst_strings = std::max(worst_strings, t.strings);
      }
    }
  }
  INFO("worst against the untouched twin: board " << worst_board << ", strings " << worst_strings);
  CHECK(worst_board <= 1e-14);
}
