#pragma once
// Test fixtures for a cluster's job plan and job path (core/include/bdsm/junctions/{job_plan,
// cluster_job}.hpp; the P3 plan, P3.3 to P3.5):
// - PlanScene: a hand-built cluster whose plan has every kind of unit and piece: host rows of two
//   hosts holding run pieces of one and of two strings, per-bank pieces, rows that carry only a
//   junction's port, strings on no row (a run piece of two, a per-bank string), and, when asked
//   (set_split), the board (6 ports: ModalBank's generic path) split into mode and port ranges, or
//   (set_forms) strings that are units of their own or split, their rows in the strings form; a
//   hammer with contacts on three strings, a rigid junction and two spring-dampers, one of them on a
//   row that carries strings (the board's port 0, so that its strings' reactions chain onto the effort
//   the solve scatters there, e_S). The three junctions meet on the plate's one port, each through a
//   solver port of its own, so that the solve's three efforts there are summed into the plate's
//   effort in port order (the scatter's order). Its expected plan is written out by hand
//   (expected_rows, expected_rowless). Templated on the sample type T.
// - BoardPair: two boards on that path at once, neither of them the cluster's first bank, each split as
//   asked, with a host bank that is never split between them, so that a range unit that took another
//   bank's modes, ports or rows would show.
// - snapshot(): every state a step changes, as doubles, compared bit for bit.
// - HookLog: hooks that log each call (which hook, the sample, Audit), checked against the samples
//   a job ran.
// - TrailLog: hooks with a trailing output unit that count their calls and those out of order.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <memory>
#include <span>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/config.hpp"
#include "bdsm/junctions/cluster.hpp"
#include "bdsm/junctions/contact.hpp"
#include "bdsm/junctions/job_plan.hpp"
#include "bdsm/resonators/cb_string.hpp"
#include "bdsm/resonators/modal_bank.hpp"
#include "bdsm/resonators/mode_design.hpp"
#include "bdsm/resonators/string_layout.hpp"
#include "bdsm/resonators/string_modes.hpp"
#include "bdsm/rt/arena.hpp"

#include "test_util.hpp"

namespace bdsmtest::plan {

/// A string of fundamental f0 with at most max_modes modes.
inline bdsm::StringPhysics string_at(double f0, int max_modes) {
  bdsm::StringPhysics s;
  s.max_modes = max_modes;
  s.tension_n = bdsm::string_tension_for_f0(s, f0);
  return s;
}

/// Resonant modes with weights on every port of a bank.
template <class T>
void fill_bank(bdsm::ModalBank<T>& bank, double f1, double decay, double mass, double fs, double seed) {
  for (int n = 0; n < bank.modes(); ++n) {
    bdsm::ModeCoeffs c;
    REQUIRE(bdsm::design_resonant_mode(f1 * (1.0 + 0.83 * n), decay * (1.0 + 0.1 * n), mass, fs, c) ==
            bdsm::Status::ok);
    bank.set_mode(n, c);
    for (int p = 0; p < bank.ports(); ++p) bank.set_weight(p, n, std::sin((n + 1) * (0.37 + seed) * (p + 1)));
  }
  bank.prepare();
}

/// One string of the scene: its host (bank index, -1: none), host port, weight, and its storage
/// (layout 0 or 1, or -1: an arena of its own, the per-bank path).
struct StringPlan {
  int host = 0;
  int port = 0;
  double weight = 1.0;
  int layout = 0;
  double f0 = 110.0;
  int max_modes = 12;
};

/// The scene's strings, in cluster order. Layout 0 holds strings 0-6 and 12 on segments 0-7 (one
/// port count: one interior port), so 0-6 form one run and 12 a run of its own (string 11, an arena
/// string, breaks the order); layout 1 holds 9 and 10, a run. Hosts: bank 0 (the board, 6 ports)
/// and bank 1 (the bar, 2 ports).
inline const std::vector<StringPlan>& scene_strings() {
  static const std::vector<StringPlan> plans = {
      {0, 0, 1.0, 0, 110.0, 12},   // 0  board p0, run A
      {0, 0, 0.7, 0, 110.4, 10},   // 1  board p0, run A: extends 0's piece
      {0, 1, 1.0, 0, 147.0, 9},    // 2  board p1, run A
      {0, 0, 1.0, 0, 196.0, 8},    // 3  board p0, run A: a new piece (2 sits on p1)
      {0, 1, 0.5, 0, 220.0, 7},    // 4  board p1, run A: a new piece
      {-1, 0, 1.0, 0, 262.0, 6},   // 5  no row, run A: a rowless piece
      {-1, 0, 1.0, 0, 294.0, 6},   // 6  no row, run A: extends 5's rowless piece
      {0, 2, 1.0, -1, 330.0, 9},   // 7  board p2, per-bank
      {0, 2, 0.8, -1, 349.0, 9},   // 8  board p2, per-bank: a piece of its own
      {1, 0, 1.0, 1, 392.0, 8},    // 9  bar p0, run B
      {1, 0, 0.6, 1, 440.0, 8},    // 10 bar p0, run B: extends 9's piece
      {-1, 0, 1.0, -1, 494.0, 5},  // 11 no row, per-bank: a rowless unit
      {0, 3, 1.0, 0, 523.0, 7},    // 12 board p3, run C (layout 0, segment 7)
  };
  return plans;
}

/// The expected plan, by hand. The host rows, in build_hosts' order: per host in bank order, its
/// rows that carry strings in bank-port order, then the others (here junction ports). Each row's
/// pieces as {first string, count, is a run piece}. A junction's port on a row with strings (board
/// p0) adds no row: the row is there for its strings.
struct PieceView {
  int first;
  int count;
  bool run;
  friend bool operator==(const PieceView&, const PieceView&) = default;
};
/// Rows with runs on (prepare()'s default) and with set_string_runs(false).
inline std::vector<std::vector<PieceView>> expected_rows(bool runs) {
  if (runs)
    return {
        {{0, 2, true}, {3, 1, true}},    // 0: board p0, also a spring-damper's port
        {{2, 1, true}, {4, 1, true}},    // 1: board p1
        {{7, 1, false}, {8, 1, false}},  // 2: board p2
        {{12, 1, true}},                 // 3: board p3
        {},                              // 4: board p5, the spring-damper's port only
        {{9, 2, true}},                  // 5: bar p0
        {},                              // 6: bar p1, the rigid junction's port only
    };
  return {
      {{0, 1, false}, {1, 1, false}, {3, 1, false}},
      {{2, 1, false}, {4, 1, false}},
      {{7, 1, false}, {8, 1, false}},
      {{12, 1, false}},
      {},
      {{9, 1, false}, {10, 1, false}},
      {},
  };
}
/// The units on no row, in string order: one piece each.
inline std::vector<PieceView> expected_rowless(bool runs) {
  if (runs) return {{5, 2, true}, {11, 1, false}};
  return {{5, 1, false}, {6, 1, false}, {11, 1, false}};
}

/// What a test asks of one string of a scene, before prepare(): to be a unit of its own
/// (Cluster::set_string_units), or its passes split (set_string_ranges).
struct StringForm {
  int string = 0;       ///< the string's index
  bool unit = false;    ///< a unit of its own
  int mode_ranges = 1;  ///< the mode ranges asked (with port_ranges 1: not split)
  int port_ranges = 1;  ///< the port ranges asked
  /// A split is asked.
  [[nodiscard]] bool split() const { return mode_ranges != 1 || port_ranges != 1; }
};
/// Asks cluster c for `forms`; every ask accepted.
template <class T>
void ask_forms(bdsm::Cluster<T>& c, const std::vector<StringForm>& forms) {
  for (const StringForm& f : forms) {
    if (f.unit) REQUIRE(c.set_string_units(f.string, true) == bdsm::Status::ok);
    if (f.split()) REQUIRE(c.set_string_ranges(f.string, f.mode_ranges, f.port_ranges) == bdsm::Status::ok);
  }
}
/// The range room `forms` take, as Cluster::set_string_ranges counts them: mode ranges, port ranges.
inline std::pair<int, int> range_room(const std::vector<StringForm>& forms) {
  std::pair<int, int> room{0, 0};
  for (const StringForm& f : forms)
    if (f.split()) {
      room.first += f.mode_ranges;
      room.second += f.port_ranges;
    }
  return room;
}

/// The scene (the file comment). Its banks: 0 board (12 modes, 6 ports), 1 bar (3 modes, 2 ports),
/// 2 plate (5 modes, 1 port), 3 hammer (a rigid body, 1 port).
template <class T>
struct PlanScene {
  double fs = 48000.0;
  std::vector<std::unique_ptr<bdsmtest::OwnedBank<T>>> banks;
  std::vector<std::unique_ptr<bdsm::HeapArena>> arenas;
  std::vector<std::unique_ptr<bdsm::StringLayout<T>>> layouts;
  std::vector<std::unique_ptr<bdsm::CBString<T>>> strings;
  std::unique_ptr<bdsmtest::OwnedCluster<T>> oc;
  std::vector<int> contacts;
  int string_row_junction = -1;  ///< the spring-damper on board p0, a row with strings (add_parts)
  /// The three junctions on the plate's port, in the order of their solver ports there: the rigid
  /// junction, the spring-damper to board p5, the string-row one (add_parts).
  int plate_junctions[3] = {-1, -1, -1};
  std::vector<std::pair<int, int>> extra_hosts;  ///< the extra strings' (host bank, port), in order
  int bound_ = 1;                                ///< build()'s participant bound
  bool runs_ = true;                             ///< build()'s runs
  int extra_ = 0;                                ///< build()'s room for extra strings
  int split_modes_ = 1;                          ///< the board's mode ranges asked (set_split)
  int split_ports_ = 1;                          ///< the board's port ranges asked (set_split)
  bool trailing_ = false;                        ///< the job's trailing output unit asked (set_trailing)
  std::vector<StringForm> forms_;                ///< the strings asked to be units or split (set_forms)
  /// The strings build() gives a dashpot (on their one interior port, c = kDashC) when asked: two of
  /// run A (so its pieces take the dashpot path), one of run B, a per-bank string on a row and the
  /// rowless per-bank one. None of them carries a contact (strings 0, 3 and 7 do: a dashpot's port is
  /// no solver port).
  static constexpr int kDashed[5] = {1, 4, 9, 8, 11};
  static constexpr double kDashC = 0.4;  ///< their dashpots' c [kg/s]

  bdsm::Cluster<T>& cl() { return oc->cluster; }

  /// The capacity: room for the scene and for `extra_strings` more, with participant bound `bound`,
  /// room for `mode_room` mode ranges and `port_room` port ranges (Capacity::mode_ranges and
  /// port_ranges), `trailing` trailing output units (Capacity::trailing_units), and room for
  /// `string_units` strings that are units or split (Capacity::string_units).
  static typename bdsm::Cluster<T>::Capacity capacity(int bound, int extra_strings = 0, int mode_room = 0,
                                                      int port_room = 0, int trailing = 0,
                                                      int string_units = 0) {
    typename bdsm::Cluster<T>::Capacity c{.banks = 6,
                                          .strings = 13 + extra_strings,
                                          .ports = 16,
                                          .junctions = 3,
                                          .contacts = 4,
                                          .terms = 24,
                                          .host_ports = 8};
    c.max_participants = bound;
    c.mode_ranges = mode_room;
    c.port_ranges = port_room;
    c.trailing_units = trailing;
    c.string_units = string_units;
    return c;
  }
  /// The capacity build() and rebuild_cluster() carve: build()'s arguments, the splits' room, the trailing
  /// unit and the strings' forms asked (room for every string to be a unit or split, where any is).
  [[nodiscard]] typename bdsm::Cluster<T>::Capacity asked_capacity() const {
    const auto [m, q] = range_room(forms_);
    const int units = forms_.empty() ? 0 : static_cast<int>(scene_strings().size()) + extra_;
    return capacity(bound_, extra_, (split() ? split_modes_ : 0) + m, (split() ? split_ports_ : 0) + q,
                    trailing_ ? 1 : 0, units);
  }

  /// Ask build() (and rebuild_cluster()) to split the board's passes into m mode ranges and p port
  /// ranges (Cluster::set_bank_ranges, before prepare()), with just that much room in the capacity;
  /// 1 and 1 (the default): no split and no room. Call before build().
  void set_split(int m, int p) {
    split_modes_ = m;
    split_ports_ = p;
  }
  /// A split is asked (set_split other than 1 and 1): the capacity has room for just that one.
  [[nodiscard]] bool split() const { return split_modes_ != 1 || split_ports_ != 1; }
  /// Ask build() (and rebuild_cluster()) to make the scene's strings units or to split them as `forms` say
  /// (ask_forms, before prepare()), with the splits' room just that and room for every string to be a unit;
  /// none by default. Call before build().
  void set_forms(std::vector<StringForm> forms) { forms_ = std::move(forms); }
  /// Ask build() (and rebuild_cluster()) for a trailing output unit in the cluster's jobs, which a
  /// hooks type with a trail needs (bdsm::TrailingJobHooks); none by default. Call before build().
  void set_trailing(bool on) { trailing_ = on; }

  /// Build the scene: the banks, the strings (layout strings carved in segment order), the cluster
  /// with participant bound `bound` and room for `extra_strings` more strings, prepared; runs off
  /// with runs = false; with dashpots, the kDashed strings' dashpots engaged. The hammer flies at its
  /// three strings.
  void build(int bound, bool runs = true, int extra_strings = 0, bool dashpots = false) {
    bound_ = bound;
    runs_ = runs;
    extra_ = extra_strings;
    banks.push_back(std::make_unique<bdsmtest::OwnedBank<T>>(12, 6, fs));  // 0: board
    banks.push_back(std::make_unique<bdsmtest::OwnedBank<T>>(3, 2, fs));   // 1: bar
    banks.push_back(std::make_unique<bdsmtest::OwnedBank<T>>(5, 1, fs));   // 2: plate
    banks.push_back(std::make_unique<bdsmtest::OwnedBank<T>>(1, 1, fs));   // 3: hammer
    fill_bank(banks[0]->bank, 55.0, 15.0, 0.4, fs, 0.0);
    fill_bank(banks[1]->bank, 140.0, 8.0, 0.05, fs, 0.21);
    fill_bank(banks[2]->bank, 310.0, 4.0, 0.02, fs, 0.47);
    bdsm::ModeCoeffs hc;
    REQUIRE(bdsm::design_rigid_body(0.008, fs, hc) == bdsm::Status::ok);
    banks[3]->bank.set_mode(0, hc);
    banks[3]->bank.set_weight(0, 0, 1.0);
    banks[3]->bank.prepare();
    const std::vector<StringPlan>& plans = scene_strings();
    for (int l = 0; l < 2; ++l) {
      typename bdsm::StringLayout<T>::Capacity cap{0, 0, bdsm::StringLayout<T>::kMaxPorts};
      for (const StringPlan& p : plans)
        if (p.layout == l) {
          ++cap.strings;
          cap.modes += bdsm::string_mode_count(string_at(p.f0, p.max_modes), fs);
        }
      arenas.push_back(std::make_unique<bdsm::HeapArena>(bdsm::StringLayout<T>::required_bytes(cap)));
      layouts.push_back(std::make_unique<bdsm::StringLayout<T>>());
      REQUIRE(layouts.back()->init(*arenas.back(), cap) == bdsm::Status::ok);
    }
    for (std::size_t i = 0; i < plans.size(); ++i) {
      const StringPlan& p = plans[i];
      const bdsm::StringPhysics ph = string_at(p.f0, p.max_modes);
      const int modes = bdsm::string_mode_count(ph, fs);
      strings.push_back(std::make_unique<bdsm::CBString<T>>());
      bdsm::CBString<T>& s = *strings.back();
      if (p.layout >= 0) {
        REQUIRE(s.init(*layouts[static_cast<std::size_t>(p.layout)], modes, 1, fs) == bdsm::Status::ok);
      } else {
        arenas.push_back(std::make_unique<bdsm::HeapArena>(bdsm::CBString<T>::required_bytes(modes, 1)));
        REQUIRE(s.init(*arenas.back(), modes, 1, fs) == bdsm::Status::ok);
      }
      const double pos[1] = {0.11 + 0.013 * static_cast<double>(i)};
      REQUIRE(bdsm::configure_cb_string(s, ph, pos) == bdsm::Status::ok);
      if (dashpots &&
          std::find(std::begin(kDashed), std::end(kDashed), static_cast<int>(i)) != std::end(kDashed)) {
        REQUIRE(s.set_dashpot_port(0) == bdsm::Status::ok);  // then prepare(), then c (CBString's order)
        REQUIRE(s.prepare() == bdsm::Status::ok);
        REQUIRE(s.set_dashpot(kDashC) == bdsm::Status::ok);
      }
    }
    oc = std::make_unique<bdsmtest::OwnedCluster<T>>(asked_capacity(), fs);
    add_parts();
    REQUIRE(cl().prepare() == bdsm::Status::ok);
    strike(2.5);
  }

  /// One more per-bank string (f0 [Hz]) on (host, port), added to the cluster (unprepared after it,
  /// as every add_* leaves it); false when the capacity has no room left.
  bool add_extra_string(int host, int port, double f0) {
    if (static_cast<int>(extra_hosts.size()) >= extra_) return false;
    const bdsm::StringPhysics ph = string_at(f0, 6);
    const int modes = bdsm::string_mode_count(ph, fs);
    arenas.push_back(std::make_unique<bdsm::HeapArena>(bdsm::CBString<T>::required_bytes(modes, 1)));
    strings.push_back(std::make_unique<bdsm::CBString<T>>());
    REQUIRE(strings.back()->init(*arenas.back(), modes, 1, fs) == bdsm::Status::ok);
    const double pos[1] = {0.29 + 0.01 * static_cast<double>(extra_hosts.size())};
    REQUIRE(bdsm::configure_cb_string(*strings.back(), ph, pos) == bdsm::Status::ok);
    extra_hosts.emplace_back(host, port);
    REQUIRE(cl().add_string(strings.back().get(), host, port, 1.0) == static_cast<int>(strings.size()) - 1);
    return true;
  }

  /// The cluster initialized again on a new arena, its parts added again as build() adds them, the extra
  /// strings included, and prepared. The parts keep their state; the cluster's own (contacts, junctions,
  /// clock) starts again, and its binding is gone (Cluster::init). The last arena goes only after the
  /// init(), whose quiesce it waits for: until then a worker late to leave the last job may read it.
  void rebuild_cluster() {
    auto arena = std::make_unique<bdsm::HeapArena>(bdsm::Cluster<T>::required_bytes(asked_capacity()));
    REQUIRE(cl().init(*arena, asked_capacity(), fs) == bdsm::Status::ok);
    oc->arena = std::move(arena);
    add_parts();
    REQUIRE(cl().prepare() == bdsm::Status::ok);
  }

  /// Every part into the cluster, as build() adds them: the banks, the scene's strings and the extra
  /// ones, the hammer's three contacts, the rigid junction (bar p1 to the plate), and the two
  /// spring-dampers from the plate: to board p5, a row with no string, and to board p0, the row of
  /// strings 0, 1 and 3 (string_row_junction). Each junction reaches the plate's one port through a
  /// solver port of its own (plate_junctions).
  void add_parts() {
    bdsm::Cluster<T>& c = cl();
    if (!runs_) REQUIRE(c.set_string_runs(false) == bdsm::Status::ok);
    for (auto& b : banks) REQUIRE(c.add_bank(&b->bank) >= 0);
    const std::vector<StringPlan>& plans = scene_strings();
    for (std::size_t i = 0; i < plans.size(); ++i)
      REQUIRE(c.add_string(strings[i].get(), plans[i].host, plans[i].port, plans[i].weight) ==
              static_cast<int>(i));
    for (std::size_t e = 0; e < extra_hosts.size(); ++e)
      REQUIRE(c.add_string(strings[plans.size() + e].get(), extra_hosts[e].first, extra_hosts[e].second,
                           1.0) == static_cast<int>(plans.size() + e));
    contacts.clear();
    const int ph = c.bank_port(3, 0);
    const bdsm::ContactLaw felt = bdsm::ContactLaw::from_reference(130.0, 1e-3, 2.6, 0.1);
    for (const int s : {0, 3, 7}) {  // one hammer on three strings: the joint contact solve
      const bdsm::Term row[2] = {{ph, 1.0}, {c.string_port(s, 0), -1.0}};
      contacts.push_back(c.add_contact(row, felt));
      REQUIRE(contacts.back() >= 0);
    }
    // The plate's one bank port takes three solver ports, one per junction (bank_port() adds a new
    // one at each call): the solve gives each its own effort, and the effort rows start from their
    // sum, added in port order (cluster_job.hpp's X3; step()'s apply_phase). With three non-zero
    // efforts on one slot that order is the sum's rounding (with two, addition commutes): a job path
    // that scattered them in reverse port order passed every job test while the three junctions
    // shared one solver port.
    const int pp = c.bank_port(2, 0);
    const bdsm::Term rigid[2] = {{c.bank_port(1, 1), 1.0}, {pp, -1.0}};
    plate_junctions[0] = c.add_rigid(rigid);
    REQUIRE(plate_junctions[0] >= 0);
    const int board_p5 = c.bank_port(0, 5);
    const bdsm::Term spring[2] = {{board_p5, 1.0}, {c.bank_port(2, 0), -1.0}};
    plate_junctions[1] = c.add_spring_damper(spring, 3e4, 2.0);
    REQUIRE(plate_junctions[1] >= 0);
    // A solver port on a row that carries strings: the solve's effort there, e_S, is scattered onto
    // the row's board effort first, and the row's strings chain their reactions onto it in string
    // order (cluster_job.hpp's X3 and R3; step()'s apply_phase). On the junction-only rows above the
    // chain is empty, so without this port no scene here shows where the chain starts: a job path
    // that chained the reactions from +0 and added e_S last passed every job test before it.
    const int board_p0 = c.bank_port(0, 0);
    const bdsm::Term string_row[2] = {{board_p0, 1.0}, {c.bank_port(2, 0), -1.0}};
    string_row_junction = c.add_spring_damper(string_row, 2e4, 1.5);
    REQUIRE(string_row_junction >= 0);
    plate_junctions[2] = string_row_junction;
    // The splits and the strings' forms, asked before prepare() builds the plan (init() forgets them).
    if (split()) REQUIRE(c.set_bank_ranges(0, split_modes_, split_ports_) == bdsm::Status::ok);
    ask_forms(c, forms_);
  }

  /// Throw the hammer at its strings at speed v [m/s] (from just outside contact).
  void strike(double v) {
    for (const int k : contacts) cl().set_contact_compression(k, -2e-5);
    banks[3]->bank.set_state(0, 0.0, v);
  }

  /// The known efforts and restrikes of sample k (called before that sample on both twins).
  void events(std::int64_t k) {
    bdsm::Cluster<T>& c = cl();
    if (k % 97 == 3) c.external_string_effort(1, 0, 0.3);
    if (k % 131 == 50) c.external_string_effort(11, 0, -0.2);
    if (k % 61 == 11) c.external_bank_effort(0, 3, 0.02);
    if (k == 1500) strike(4.0);
  }

  /// Every state a step changes, as doubles (float widens exactly).
  [[nodiscard]] std::vector<double> snapshot() const {
    std::vector<double> x;
    const auto bank = [&x](const bdsm::ModalBank<T>& b) {
      for (int n = 0; n < b.modes(); ++n) {
        x.push_back(b.position(n));
        x.push_back(b.velocity(n));
      }
      for (int p = 0; p < b.ports(); ++p) {
        x.push_back(b.flow_now(p));
        x.push_back(b.flow_free(p));
        x.push_back(b.flow_end(p));
        x.push_back(b.external_effort(p));
      }
    };
    for (const auto& s : strings) {
      bank(s->bank());
      x.push_back(s->u_b());
      x.push_back(s->v_b());
      x.push_back(s->R0());
    }
    for (const auto& b : banks) bank(b->bank);
    const bdsm::Cluster<T>& c = oc->cluster;
    for (int k = 0; k < c.contacts(); ++k) {
      x.push_back(c.contact_state(k).force);
      x.push_back(c.contact_state(k).compression);
    }
    x.push_back(c.energy());
    x.push_back(static_cast<double>(c.sample_time()));
    const bdsm::ClusterAudit& a = c.last_audit();
    for (const double v : {a.dissipated, a.ext_work, a.constraint_work, a.contact_dissipated,
                           a.contact_actual_dissipated, a.gross_work, a.prediction_error, a.parametric_work})
      x.push_back(v);
    return x;
  }
};

/// Two boards split at once (the file comment). Banks: 0 the hammer (a rigid body, 1 port), 1 board A (9
/// modes, 5 ports), 2 the bar (3 modes, 4 ports: off the generic path, so never split), 3 board B (14 modes,
/// 7 ports). Seven strings, each in an arena of its own (the per-bank path), on rows of A, B and the bar in
/// turn (kPlaces); the hammer in contact with a string of each board; a spring-damper from A's port 4, a
/// row with no string, to B's port 1, which carries two.
template <class T>
struct BoardPair {
  static constexpr int kA = 1;    ///< board A's bank index
  static constexpr int kBar = 2;  ///< the bar's
  static constexpr int kB = 3;    ///< board B's
  /// One string's place: its host bank and port, its weight there, its fundamental [Hz], its modes at most.
  struct Place {
    int bank;
    int port;
    double weight;
    double f0;
    int max_modes;
  };
  static constexpr Place kPlaces[7] = {
      {kA, 0, 1.0, 110.0, 9},   {kB, 1, 0.8, 147.0, 8}, {kA, 3, 1.0, 196.0, 7}, {kB, 1, 1.0, 220.0, 6},
      {kBar, 0, 1.0, 262.0, 6}, {kB, 6, 1.0, 330.0, 5}, {kA, 0, 0.6, 392.0, 5}};

  double fs = 48000.0;
  std::vector<std::unique_ptr<bdsmtest::OwnedBank<T>>> banks;
  std::vector<std::unique_ptr<bdsm::HeapArena>> arenas;
  std::vector<std::unique_ptr<bdsm::CBString<T>>> strings;
  std::unique_ptr<bdsmtest::OwnedCluster<T>> oc;
  std::vector<int> contacts;  ///< the hammer's: on string 0 (A) and string 3 (B)
  int spring = -1;            ///< the spring-damper between the boards

  bdsm::Cluster<T>& cl() { return oc->cluster; }

  /// Build the scene, prepared, with participant bound `bound`, board A's passes split into a.first mode
  /// ranges and a.second port ranges and board B's into b's (1 and 1: that board whole), and `bar`'s asked
  /// of the bar, which stays whole; the capacity's room just what is asked; the hammer flies at its strings.
  void build(int bound, std::pair<int, int> a, std::pair<int, int> b, std::pair<int, int> bar = {1, 1}) {
    banks.push_back(std::make_unique<bdsmtest::OwnedBank<T>>(1, 1, fs));   // 0: the hammer
    banks.push_back(std::make_unique<bdsmtest::OwnedBank<T>>(9, 5, fs));   // 1: board A
    banks.push_back(std::make_unique<bdsmtest::OwnedBank<T>>(3, 4, fs));   // 2: the bar
    banks.push_back(std::make_unique<bdsmtest::OwnedBank<T>>(14, 7, fs));  // 3: board B
    bdsm::ModeCoeffs hc;
    REQUIRE(bdsm::design_rigid_body(0.008, fs, hc) == bdsm::Status::ok);
    banks[0]->bank.set_mode(0, hc);
    banks[0]->bank.set_weight(0, 0, 1.0);
    banks[0]->bank.prepare();
    fill_bank(banks[1]->bank, 62.0, 12.0, 0.3, fs, 0.05);
    fill_bank(banks[2]->bank, 150.0, 8.0, 0.05, fs, 0.21);
    fill_bank(banks[3]->bank, 48.0, 9.0, 0.5, fs, 0.33);
    for (const Place& p : kPlaces) {
      const bdsm::StringPhysics ph = string_at(p.f0, p.max_modes);
      const int modes = bdsm::string_mode_count(ph, fs);
      arenas.push_back(std::make_unique<bdsm::HeapArena>(bdsm::CBString<T>::required_bytes(modes, 1)));
      strings.push_back(std::make_unique<bdsm::CBString<T>>());
      REQUIRE(strings.back()->init(*arenas.back(), modes, 1, fs) == bdsm::Status::ok);
      const double pos[1] = {0.13};
      REQUIRE(bdsm::configure_cb_string(*strings.back(), ph, pos) == bdsm::Status::ok);
    }
    typename bdsm::Cluster<T>::Capacity c{
        .banks = 4, .strings = 7, .ports = 8, .junctions = 1, .contacts = 2, .terms = 8, .host_ports = 8};
    c.max_participants = bound;
    const auto split = [](std::pair<int, int> x) { return x.first > 1 || x.second > 1; };
    c.mode_ranges = (split(a) ? a.first : 0) + (split(b) ? b.first : 0) + (split(bar) ? bar.first : 0);
    c.port_ranges = (split(a) ? a.second : 0) + (split(b) ? b.second : 0) + (split(bar) ? bar.second : 0);
    oc = std::make_unique<bdsmtest::OwnedCluster<T>>(c, fs);
    bdsm::Cluster<T>& cl = oc->cluster;
    for (auto& x : banks) REQUIRE(cl.add_bank(&x->bank) >= 0);
    for (std::size_t s = 0; s < strings.size(); ++s)
      REQUIRE(cl.add_string(strings[s].get(), kPlaces[s].bank, kPlaces[s].port, kPlaces[s].weight) ==
              static_cast<int>(s));
    const int ph = cl.bank_port(0, 0);
    const bdsm::ContactLaw felt = bdsm::ContactLaw::from_reference(130.0, 1e-3, 2.6, 0.1);
    for (const int s : {0, 3}) {
      const bdsm::Term row[2] = {{ph, 1.0}, {cl.string_port(s, 0), -1.0}};
      contacts.push_back(cl.add_contact(row, felt));
      REQUIRE(contacts.back() >= 0);
    }
    const bdsm::Term row[2] = {{cl.bank_port(kA, 4), 1.0}, {cl.bank_port(kB, 1), -1.0}};
    spring = cl.add_spring_damper(row, 2e4, 1.5);
    REQUIRE(spring >= 0);
    REQUIRE(cl.set_bank_ranges(kBar, bar.first, bar.second) == bdsm::Status::ok);
    REQUIRE(cl.set_bank_ranges(kA, a.first, a.second) == bdsm::Status::ok);
    REQUIRE(cl.set_bank_ranges(kB, b.first, b.second) == bdsm::Status::ok);
    REQUIRE(cl.prepare() == bdsm::Status::ok);
    strike(2.5);
  }

  /// Throw the hammer at its two strings at speed v [m/s] (from just outside contact).
  void strike(double v) {
    for (const int k : contacts) cl().set_contact_compression(k, -2e-5);
    banks[0]->bank.set_state(0, 0.0, v);
  }
};

/// Bitwise equality of two snapshots (+0 and -0 differ; a NaN equals a NaN of the same bits).
inline bool same_bits(const std::vector<double>& a, const std::vector<double>& b) {
  if (a.size() != b.size()) return false;
  for (std::size_t i = 0; i < a.size(); ++i) {
    std::uint64_t x = 0;
    std::uint64_t y = 0;
    std::memcpy(&x, &a[i], sizeof x);
    std::memcpy(&y, &b[i], sizeof y);
    if (x != y) return false;
  }
  return true;
}

/// Hooks that log their calls: which hook (0 at_sample_begin, 1 after_tail, 2 at_sample_end), the
/// job's sample and Audit, into a fixed buffer (the hooks are nonblocking).
struct HookLog {
  struct Call {
    int hook;
    int sample;
    bool audit;
  };
  Call calls[3 * bdsm::kControlPeriod] = {};
  int n = 0;
  int dropped = 0;
  void clear() noexcept { n = dropped = 0; }
  void add(int hook, int sample, bool audit) noexcept BDSM_NONBLOCKING {
    if (n < static_cast<int>(std::size(calls)))
      calls[n++] = Call{hook, sample, audit};
    else
      ++dropped;
  }
  template <bool Audit>
  void at_sample_begin(int sample) noexcept BDSM_NONBLOCKING {
    add(0, sample, Audit);
  }
  template <bool Audit>
  void after_tail(int sample) noexcept BDSM_NONBLOCKING {
    add(1, sample, Audit);
  }
  template <bool Audit>
  void at_sample_end(int sample) noexcept BDSM_NONBLOCKING {
    add(2, sample, Audit);
  }
  /// The log of a job of `samples` samples with Audit `audit`: begin, tail, end per sample, in order.
  [[nodiscard]] bool is_job(int samples, bool audit) const noexcept {
    if (dropped != 0 || n != 3 * samples) return false;
    for (int i = 0; i < n; ++i) {
      const Call& c = calls[i];
      if (c.hook != i % 3 || c.sample != i / 3 || c.audit != audit) return false;
    }
    return true;
  }
};

/// Hooks with a trailing output unit (bdsm::TrailingJobHooks) that count their calls: the driver's ends of
/// samples, the unit's trails, participant 0's after_job. A trail out of its job's sample order, or an
/// after_job before the job's last trail, counts as misplaced.
struct TrailLog {
  int ends = 0;       ///< at_sample_end calls (the driver's)
  int jobs = 0;       ///< after_job calls (participant 0's)
  int trails = 0;     ///< trail calls (the unit's, one participant per job)
  int next = 0;       ///< the sample the unit's next trail must be
  int misplaced = 0;  ///< trails out of sample order, and after_jobs before the job's last trail
  template <bool Audit>
  void at_sample_begin(int /*sample*/) noexcept BDSM_NONBLOCKING {}
  template <bool Audit>
  void after_tail(int /*sample*/) noexcept BDSM_NONBLOCKING {}
  template <bool Audit>
  void at_sample_end(int /*sample*/) noexcept BDSM_NONBLOCKING {
    ++ends;
  }
  template <bool Audit>
  void trail(int sample) noexcept BDSM_NONBLOCKING {
    misplaced += sample == next ? 0 : 1;
    ++next;
    ++trails;
  }
  template <bool Audit>
  void after_job(int samples) noexcept BDSM_NONBLOCKING {
    misplaced += next == samples ? 0 : 1;
    next = 0;
    ++jobs;
  }
};
static_assert(bdsm::TrailingJobHooks<TrailLog>);
static_assert(!bdsm::TrailingJobHooks<HookLog> && !bdsm::TrailingJobHooks<bdsm::NoJobHooks>);

/// Hooks that name a trailing unit's member and do not have both as TrailingJobHooks asks: a trail alone, an
/// after_job alone, a trail that may throw, two that are no templates on Audit, two that take something else,
/// two that are private. A cluster that took them would never call them; Cluster::bind_executor refuses them
/// at compile time (TrailsAsDocumented, checked below, since a refusal is a build that fails).
struct TrailWithoutEnd : bdsm::NoJobHooks {
  template <bool Audit>
  void trail(int /*sample*/) noexcept {}
};
struct EndWithoutTrail : bdsm::NoJobHooks {
  template <bool Audit>
  void after_job(int /*samples*/) noexcept {}
};
struct ThrowingTrail : bdsm::NoJobHooks {
  template <bool Audit>
  void trail(int /*sample*/) {}
  template <bool Audit>
  void after_job(int /*samples*/) noexcept {}
};
struct UntemplatedTrail : bdsm::NoJobHooks {
  void trail(int /*sample*/) noexcept {}
  void after_job(int /*samples*/) noexcept {}
};
struct OtherTrail : bdsm::NoJobHooks {
  template <bool Audit>
  void trail(int /*sample*/, int /*samples*/) noexcept {}
  template <bool Audit>
  void after_job() noexcept {}
};
class HiddenTrail : public bdsm::NoJobHooks {
  template <bool Audit>
  void trail(int /*sample*/) noexcept {}
  template <bool Audit>
  void after_job(int /*samples*/) noexcept {}
};
static_assert(bdsm::TrailsAsDocumented<TrailLog> && bdsm::TrailsAsDocumented<HookLog> &&
              bdsm::TrailsAsDocumented<bdsm::NoJobHooks>);
static_assert(!bdsm::TrailsAsDocumented<TrailWithoutEnd> && !bdsm::TrailsAsDocumented<EndWithoutTrail> &&
              !bdsm::TrailsAsDocumented<const EndWithoutTrail> && !bdsm::TrailsAsDocumented<ThrowingTrail> &&
              !bdsm::TrailsAsDocumented<UntemplatedTrail> && !bdsm::TrailsAsDocumented<OtherTrail> &&
              !bdsm::TrailsAsDocumented<HiddenTrail>);

/// Hooks that name neither member, of shapes a lookup that derives from them could refuse, or draw a warning
/// from: an interface (a virtual function, its destructor protected), hooks that only they may destroy (a
/// private virtual destructor) or that nothing destroys (a deleted one), a union, a final class and const
/// ones. All are taken. A trail of another form is still seen in an interface, and one that may throw beside
/// a virtual destructor: refused.
class HooksInterface : public bdsm::NoJobHooks {
 public:
  virtual void tell(int sample) noexcept = 0;

 protected:
  ~HooksInterface() = default;
};
class SelfOwnedHooks : public bdsm::NoJobHooks {
  virtual ~SelfOwnedHooks() = default;
};
struct EndlessHooks : bdsm::NoJobHooks {
  virtual ~EndlessHooks() = delete;
};
union UnionHooks {
  int i;
  float f;
};
class InterfaceWithTrail : public HooksInterface {
 public:
  virtual void trail(int sample) noexcept = 0;

 protected:
  ~InterfaceWithTrail() = default;
};
struct FinalHooks final : bdsm::NoJobHooks {};
struct VirtualThrowingTrail : ThrowingTrail {
  virtual ~VirtualThrowingTrail() = default;
};
static_assert(bdsm::TrailsAsDocumented<HooksInterface> && bdsm::TrailsAsDocumented<SelfOwnedHooks> &&
              bdsm::TrailsAsDocumented<EndlessHooks> && bdsm::TrailsAsDocumented<UnionHooks> &&
              bdsm::TrailsAsDocumented<FinalHooks> && bdsm::TrailsAsDocumented<const HookLog>);
static_assert(!bdsm::TrailsAsDocumented<InterfaceWithTrail> && !bdsm::TrailsAsDocumented<const HiddenTrail> &&
              !bdsm::TrailsAsDocumented<VirtualThrowingTrail>);

}  // namespace bdsmtest::plan
