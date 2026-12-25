// -- Tests / wide board: a bank with more than 32 ports in a cluster ----------------------------------------
// OBJECT:    the tests of the cluster's wide banks (Cluster::Capacity::wide_ports): a soundboard on which
//            each string stands on a place of its own, up to the whole piano's 234 places.
// INVARIANT: where a string stands decides nothing but which weights it meets: a place of its own with a
//            shared place's weights gives the shared place's motion; ports on which nothing stands change no
//            bit; no bank meets another's efforts; and no part made anew with other ports is stepped past an
//            end.
// ENFORCED:  by construction (each case below names what it compares with).
// SEE:       bdsm/junctions/cluster.hpp (Capacity::wide_ports, bank_row); bdsm/resonators/modal_bank.hpp
//            (kMaxArenaPorts); test_modal_bank.cpp (a wide bank alone); test_cluster_job.cpp ("... with wide
//            boards": the job path); ADR-0004 4.6 (why each string gets a place).
//
// Why it matters. A bank of up to 32 ports has its efforts in rows of 32 slots, bank b's at 32 b, and the
// views of its columns in the bank itself. A wide bank has both elsewhere. An error there would not look like
// an error: the board would hear one string where another plays, or a hammer's force. So most cases here have
// a twin: the same scene on a small board, whose way through the cluster is the one that has long been
// tested.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <random>
#include <span>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/assemblies/bridge.hpp"
#include "bdsm/assemblies/bridge_key.hpp"
#include "bdsm/assemblies/key_chord.hpp"
#include "bdsm/assemblies/standin_board.hpp"
#include "bdsm/config.hpp"
#include "bdsm/junctions/cluster.hpp"
#include "bdsm/resonators/cb_string.hpp"
#include "bdsm/resonators/modal_bank.hpp"
#include "bdsm/resonators/mode_design.hpp"
#include "bdsm/resonators/string_modes.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/rt/executor.hpp"

#include "cluster_job_fixture.hpp"
#include "test_util.hpp"

namespace {

using Bank = bdsm::ModalBank<double>;
using Cluster = bdsm::Cluster<double>;
using String = bdsm::CBString<double>;

constexpr double kFs = 48000.0;

/// A made-up board: modes from 60 Hz up, with a random shape along the bridge for each axis. The board with P
/// places has the same modes and, at place s, the weights that `shapes` has at its place s mod shapes.
struct Board {
  int modes, places;
  std::vector<double> freq_hz, decay_per_s, mass_kg, vertical, horizontal;
  Board(int modes_, int places_, int shapes) : modes(modes_), places(places_) {
    std::mt19937 rng(11);
    std::uniform_real_distribution<double> u(-1.0, 1.0);
    std::vector<double> shape;
    for (int i = 0; i < 2 * shapes * modes; ++i) shape.push_back(u(rng));
    for (int n = 0; n < modes; ++n) {
      freq_hz.push_back(60.0 + 47.0 * n);
      decay_per_s.push_back(20.0 + 2.0 * n);
      mass_kg.push_back(1.0);
    }
    for (int axis = 0; axis < 2; ++axis)
      for (int s = 0; s < places; ++s)
        for (int n = 0; n < modes; ++n) {
          const auto at = static_cast<std::size_t>((axis * shapes + s % shapes) * modes + n);
          (axis == 0 ? vertical : horizontal).push_back((axis == 0 ? 1.0 : 0.3) * shape[at]);
        }
  }
  [[nodiscard]] bdsm::BoardDescription description() const {
    bdsm::BoardDescription d;
    d.modes = modes;
    d.segments = places;
    d.freq_hz = freq_hz;
    d.decay_per_s = decay_per_s;
    d.mass_kg = mass_kg;
    d.w_vertical = vertical;
    d.w_horizontal = horizontal;
    return d;
  }
};

/// A board in a cluster with `count` strings of two polarizations each, string i on place i mod places,
/// struck by nothing yet. Every fourth string has a damper, which dampers() sets.
struct Rig {
  Board board;
  std::unique_ptr<bdsm::HeapArena> bridge_arena;
  bdsm::TwoAxisBridge<double> bridge;
  std::vector<std::unique_ptr<bdsm::HeapArena>> arenas;
  std::vector<std::unique_ptr<String>> strings;
  std::unique_ptr<bdsmtest::OwnedCluster<double>> oc;
  double damper_kg_s = 0.0;

  Rig(int modes, int places, int shapes, int count, int string_modes) : board(modes, places, shapes) {
    const bdsm::BoardDescription d = board.description();
    bridge_arena = std::make_unique<bdsm::HeapArena>(bdsm::TwoAxisBridge<double>::required_bytes(d));
    REQUIRE(bridge.init(*bridge_arena, d, kFs) == bdsm::Status::ok);
    for (int i = 0; i < 2 * count; ++i) {
      bdsm::StringPhysics p;
      p.max_modes = string_modes;
      p.tension_n = bdsm::string_tension_for_f0(p, 80.0 * std::exp2((i / 2) * 5.0 / count));
      const double at[2] = {0.12, 0.2};  // a push, and the damper's felt
      arenas.push_back(
          std::make_unique<bdsm::HeapArena>(String::required_bytes(bdsm::string_mode_count(p, kFs), 2)));
      strings.push_back(std::make_unique<String>());
      REQUIRE(strings.back()->init(*arenas.back(), bdsm::string_mode_count(p, kFs), 2, kFs) ==
              bdsm::Status::ok);
      REQUIRE(bdsm::configure_cb_string(*strings.back(), p, at) == bdsm::Status::ok);
      if (i / 2 % 4 == 0) REQUIRE(strings.back()->set_dashpot_port(1) == bdsm::Status::ok);
    }
    Cluster::Capacity c;
    c.banks = 1;
    c.strings = 2 * count;
    c.ports = c.junctions = c.contacts = c.terms = 0;
    c.host_ports = 2 * std::min(count, places);  // the places that carry a string; no row for the others
    c.wide_ports = bdsm::wide_ports(d);
    oc = std::make_unique<bdsmtest::OwnedCluster<double>>(c, kFs);
    REQUIRE(cl().add_bank(&bridge.board()) == 0);
    for (int i = 0; i < count; ++i) {
      int sv = -1, sh = -1;
      const auto s = static_cast<std::size_t>(2 * i);
      REQUIRE(bridge.attach(cl(), 0, i % places, strings[s].get(), strings[s + 1].get(), sv, sh));
      REQUIRE((sv == 2 * i && sh == 2 * i + 1));
    }
    cl().set_string_commit_hook(&Rig::commit, this);
    REQUIRE(cl().prepare() == bdsm::Status::ok);
  }
  Cluster& cl() { return oc->cluster; }
  static void commit(void* ctx, int s) noexcept BDSM_NONBLOCKING {
    auto* const self = static_cast<Rig*>(ctx);
    String& x = *self->strings.data()[static_cast<std::size_t>(s)];
    (void)x.set_dashpot(self->damper_kg_s);
    (void)x.prepare();
  }
  /// The dampers down (c > 0) or up (0), at the next control tick.
  void dampers(double c_kg_s) {
    damper_kg_s = c_kg_s;
    for (std::size_t s = 0; s < strings.size(); ++s)
      if (strings[s]->dashpot_port() >= 0)
        REQUIRE(cl().stage_string_update(static_cast<int>(s)) == bdsm::Status::ok);
  }
};

}  // namespace

// ===========================================================================================================
// Strings on places of their own
// ===========================================================================================================

// Claim: a string on a place of its own moves as on a shared place with the same weights. Method: 30 strings
// on a board of 3 places (6 ports) and on one of 45 (90 ports: a wide bank), whose place s has the weights of
// the small one's place s mod 3, and whose last 15 places carry nothing. The two are one physical system, but
// the cluster solves 6 host rows in the one and 60 in the other, so they agree to rounding: every string's
// end and first modes and every mode of the board, over 3,000 samples with pushes on strings and on places,
// dampers that come down and go up again (the host update's path) and a rebuild of the host in between. The
// largest difference measured is 5e-15 of the largest value (2026-12-23).
TEST_CASE("wide board: a place of its own is a shared place with the same weights", "[wide][cluster]") {
  constexpr int kStrings = 30, kModes = 24, kFew = 3, kMany = 45;
  Rig few(kModes, kFew, kFew, kStrings, 10), many(kModes, kMany, kFew, kStrings, 10);
  REQUIRE(few.cl().host_ports() == 2 * kFew);
  REQUIRE(many.cl().host_ports() == 2 * kStrings);
  double worst_string = 0.0, worst_board = 0.0, most_string = 0.0, most_board = 0.0;
  for (int k = 0; k < 3000; ++k) {
    if (k < 40)  // three strings pushed
      for (const int s : {0, 26, 58}) {
        few.cl().external_string_effort(s, 0, 5.0);
        many.cl().external_string_effort(s, 0, 5.0);
      }
    if (k == 300)  // and four places, the last of them without a string
      for (const int p : {1, 17, 29, 44})
        for (const int axis : {0, 1}) {
          few.cl().external_bank_effort(0, axis * kFew + p % kFew, 20.0 + p);
          many.cl().external_bank_effort(0, axis * kMany + p, 20.0 + p);
        }
    for (Rig* r : {&few, &many}) {
      if (k == 800) r->dampers(2.0);
      if (k == 1500) REQUIRE(r->cl().refresh_hosts() == bdsm::Status::ok);
      if (k == 2000) r->dampers(0.0);
      r->cl().step();
    }
    for (std::size_t s = 0; s < few.strings.size(); ++s) {
      const String &a = *few.strings[s], &b = *many.strings[s];
      for (int n = 0; n < 3; ++n) {
        worst_string = std::fmax(worst_string, std::fabs(a.bank().velocity(n) - b.bank().velocity(n)));
        most_string = std::fmax(most_string, std::fabs(a.bank().velocity(n)));
      }
      worst_board = std::fmax(worst_board, std::fabs(a.v_b() - b.v_b()));
    }
    for (int n = 0; n < kModes; ++n) {
      const double a = few.bridge.board().velocity(n), b = many.bridge.board().velocity(n);
      worst_board = std::fmax(worst_board, std::fabs(a - b));
      most_board = std::fmax(most_board, std::fabs(a));
    }
  }
  INFO("strings " << worst_string / most_string << ", board " << worst_board / most_board);
  CHECK(most_board > 1e-3);
  CHECK(worst_string < 1e-13 * most_string);
  CHECK(worst_board < 1e-13 * most_board);
}

// Claim: the whole piano's 234 places on one board step stably and lose no energy unseen: over every sample
// the stored energy changes by the known efforts' work less what the audit books as lost, and it never grows
// once the pushes have ended. Method: 468 strings of 5 modes each on a board of 40 modes, 468 host rows;
// every 13th string pushed for 30 samples, 200 samples audited.
TEST_CASE("wide board: 234 places, 468 strings, and an energy balance that closes",
          "[wide][cluster][energy]") {
  constexpr int kPlaces = 234;
  Rig r(40, kPlaces, kPlaces, kPlaces, 5);
  REQUIRE(r.cl().host_ports() == 2 * kPlaces);
  double worst = 0.0;
  bool grew = false;
  for (int k = 0; k < 200; ++k) {
    if (k < 30)
      for (int s = 0; s < 2 * kPlaces; s += 13) r.cl().external_string_effort(s, 0, 8.0);
    const double before = r.cl().energy();
    r.cl().step<true>();
    const double after = r.cl().energy();
    const bdsm::ClusterAudit& a = r.cl().last_audit();
    const double scale = std::fmax(std::fmax(before, after), a.gross_work);
    if (scale > 0.0) worst = std::fmax(worst, std::fabs(after - before - a.ext_work + a.dissipated) / scale);
    grew = grew || (k >= 30 && after > before * (1.0 + 1e-12));
  }
  CHECK(r.cl().energy() > 0.0);
  CHECK(worst < 1e-12);
  CHECK_FALSE(grew);
}

// ===========================================================================================================
// A wide board beside the same board with few ports
// ===========================================================================================================

namespace {

/// The same modes in the same state, bit for bit.
bool same_state(const Bank& a, const Bank& b) {
  for (int n = 0; n < a.modes(); ++n)
    if (a.position(n) != b.position(n) || a.velocity(n) != b.velocity(n)) return false;
  return true;
}

/// The simple board `narrow` with `places` places instead of its segments: place at[k] has segment k's
/// weights, the others random ones.
struct Wider {
  std::vector<double> vertical, horizontal, kappa;
  bdsm::BoardDescription d;
  std::vector<int> at;
  Wider(const bdsm::BoardDescription& narrow, int places) : d(narrow) {
    const auto n = static_cast<std::size_t>(narrow.modes);
    std::mt19937 rng(5);
    std::uniform_real_distribution<double> u(-0.5, 0.5);
    for (std::size_t i = 0; i < n * static_cast<std::size_t>(places); ++i) {
      vertical.push_back(u(rng));
      horizontal.push_back(0.2 * u(rng));
    }
    for (int k = 0; k < narrow.segments; ++k) {
      at.push_back(k * (places - 1) / (narrow.segments - 1));
      for (std::size_t i = 0; i < n; ++i) {
        const std::size_t to = static_cast<std::size_t>(at.back()) * n + i;
        vertical[to] = narrow.w_vertical[static_cast<std::size_t>(k) * n + i];
        horizontal[to] = narrow.w_horizontal[static_cast<std::size_t>(k) * n + i];
      }
    }
    kappa.assign(static_cast<std::size_t>(places), narrow.kappa_hb[0]);
    d.segments = places;
    d.w_vertical = vertical;
    d.w_horizontal = horizontal;
    d.kappa_hb = kappa;
    d.note_segment = {};
  }
};

/// The simple board of the piano, by its defaults.
struct Simple {
  bdsm::HeapArena arena{bdsm::StandinBoard::required_bytes(bdsm::default_board_standin())};
  bdsm::StandinBoard board;
  Simple() { REQUIRE(board.init(arena, bdsm::default_board_standin()) == bdsm::Status::ok); }
};

/// 6,000 samples of an assembly after its strikes; their largest value must not be 0.
template <class Assembly>
std::vector<float> sound(Assembly& a) {
  std::vector<float> out(6000);
  a.process(out.data(), static_cast<int>(out.size()));
  float most = 0.0F;
  for (const float x : out) most = std::fmax(most, std::fabs(x));
  CHECK(most > 0.0F);
  return out;
}

}  // namespace

// Claim: ports on which nothing stands change no bit of anything, whatever acts on the board: strings, a
// hammer's contact, a spring to another board, known efforts, a second strike; and the energy balance closes
// on every step. Method: two boards of 40 and 70 ports with seven strings, a hammer and a spring between them
// (cluster_job_fixture.hpp's BoardPair), against the same with the 5 and 7 ports that are used; the energy
// of an audited step may be off by 1e-10 of itself (measured: 6e-16).
TEST_CASE("wide board: ports that nothing stands on change no bit", "[wide][cluster]") {
  using Pair = bdsmtest::plan::BoardPair<double>;
  Pair w, n;
  w.set_ports(40, 70);
  w.build(0, {1, 1}, {1, 1});
  n.build(0, {1, 1}, {1, 1});
  const auto bank = [](Pair& p, int b) -> Bank& { return p.banks[static_cast<std::size_t>(b)]->bank; };
  for (const int b : {Pair::kA, Pair::kB}) {
    for (int q = 0; q < bank(n, b).ports(); ++q)
      for (int m = 0; m < bank(n, b).modes(); ++m)
        bank(n, b).set_weight(q, m, bank(w, b).weight(w.port_of(b, q), m));
    bank(n, b).prepare();
  }
  REQUIRE(n.cl().prepare() == bdsm::Status::ok);
  n.strike(2.5);  // again, as the wide one flies since build()
  bool same = true;
  bdsmtest::AuditRun<double> audit;
  for (int k = 0; k < 3000; ++k) {
    if (k % 7 == 0)
      for (const int b : {Pair::kA, Pair::kB})
        for (int q = 0; q < bank(n, b).ports(); ++q) {
          const double e = 0.01 * std::sin(0.3 * k + q + 5.0 * b);
          n.cl().external_bank_effort(b, q, e);
          w.cl().external_bank_effort(b, w.port_of(b, q), e);
        }
    if (k == 1500) {
      n.strike(3.0);
      w.strike(3.0);
    }
    if (k % 5 == 0) {
      audit.step(w.cl(), 1e-30);
      n.cl().step<true>();
      same = same && w.cl().last_audit().dissipated == n.cl().last_audit().dissipated &&
             w.cl().last_audit().ext_work == n.cl().last_audit().ext_work;
    } else {
      w.cl().step();
      n.cl().step();
    }
    for (int b = 0; b < 4; ++b) same = same && same_state(bank(w, b), bank(n, b));
    for (std::size_t s = 0; s < 7; ++s)
      same = same && same_state(w.strings[s]->bank(), n.strings[s]->bank()) &&
             w.strings[s]->v_b() == n.strings[s]->v_b();
  }
  CHECK(same);
  CHECK(audit.max_rel_error < 1e-10);
}

// Claim: the assemblies that take a board ask their cluster for a wide one's room, and sound on it as on a
// narrow one. Method: a key alone, stepped with the board and in two small steps, and a chord of three keys,
// one of them in small steps, on the simple board and on one of 40 places that has its segments among them:
// the same output, bit for bit. (A key whose board found no room in its cluster would stand on nothing, and
// sound of nothing.)
TEST_CASE("wide board: a key and a chord sound as on a narrow board", "[wide][assemblies]") {
  const Simple simple;
  const bdsm::BoardDescription narrow = simple.board.description();
  const Wider wide(narrow, 40);
  REQUIRE(bdsm::invalid_board_field(wide.d, kFs) == nullptr);
  for (const int substeps : {0, 2}) {
    using Key = bdsm::BridgeKey<double>;
    bdsm::BridgeKeySpec spec = bdsm::default_bridge_key(60, kFs);
    spec.key.substeps = substeps;
    spec.high_band = spec.fdn = false;
    spec.segment = bdsm::board_segment_of_note(narrow, 60);
    bdsm::BridgeKeySpec there = spec;
    there.segment = wide.at[static_cast<std::size_t>(spec.segment)];
    bdsm::HeapArena a(Key::required_bytes(spec, narrow)), b(Key::required_bytes(there, wide.d));
    Key n, w;
    REQUIRE(n.init(a, spec, narrow) == bdsm::Status::ok);
    REQUIRE(w.init(b, there, wide.d) == bdsm::Status::ok);
    REQUIRE((n.strike(3.0) && w.strike(3.0)));
    CHECK(sound(w) == sound(n));
    there.high_band = true;  // the simple board's elements, which such a board does not take
    CHECK(std::string(Key::invalid_field(there, wide.d)) == "high_band");
  }
  using Chord = bdsm::KeyChord<double>;
  bdsm::KeyChordSpec spec;
  spec.keys = 3;
  spec.high_band = false;
  const int notes[3] = {48, 60, 96};
  for (int k = 0; k < 3; ++k) {
    spec.key[k] = bdsm::default_piano_key(notes[k], spec.fs);
    spec.key[k].substeps = k == 2 ? 3 : 0;
    spec.segment[k] = bdsm::board_segment_of_note(narrow, notes[k]);
  }
  bdsm::KeyChordSpec there = spec;
  for (int k = 0; k < 3; ++k) there.segment[k] = wide.at[static_cast<std::size_t>(spec.segment[k])];
  bdsm::HeapArena a(Chord::required_bytes(spec, narrow)), b(Chord::required_bytes(there, wide.d));
  Chord n, w;
  REQUIRE(n.init(a, spec, narrow) == bdsm::Status::ok);
  REQUIRE(w.init(b, there, wide.d) == bdsm::Status::ok);
  for (int k = 0; k < 3; ++k) REQUIRE((n.strike(k, 3.0) && w.strike(k, 3.0)));
  CHECK(sound(w) == sound(n));
}

// Claim: a wide bank on which no string stands meets its efforts in a job as in the serial step. (Such a bank
// is a unit of its own there, beside the rows of the boards with strings.) Method: a small board with a
// string, a plate of 50 ports without one, a spring between them, pushes on five of the plate's ports; jobs
// of 32 samples against serial steps, bit for bit.
TEST_CASE("wide board: a wide bank without strings in a job", "[wide][job]") {
  struct Scene {
    bdsmtest::OwnedBank<double> board{9, 5, kFs}, plate{8, 50, kFs};
    std::unique_ptr<bdsmtest::OwnedString<double>> string;
    std::unique_ptr<bdsmtest::OwnedCluster<double>> oc;
    Scene() {
      bdsmtest::plan::fill_bank(board.bank, 62.0, 12.0, 0.3, kFs, 0.05);
      bdsmtest::plan::fill_bank(plate.bank, 90.0, 12.0, 0.1, kFs, 0.15);
      const bdsm::StringPhysics ph = bdsmtest::plan::string_at(110.0, 9);
      string = std::make_unique<bdsmtest::OwnedString<double>>(bdsm::string_mode_count(ph, kFs), 1, kFs);
      const double pos[1] = {0.13};
      REQUIRE(bdsm::configure_cb_string(string->str, ph, pos) == bdsm::Status::ok);
      Cluster::Capacity c;
      c.banks = 2;
      c.strings = c.junctions = 1;
      c.ports = c.terms = c.host_ports = 2;
      c.contacts = 0;
      c.wide_ports = 50;
      oc = std::make_unique<bdsmtest::OwnedCluster<double>>(c, kFs);
      REQUIRE((cl().add_bank(&board.bank) == 0 && cl().add_bank(&plate.bank) == 1));
      REQUIRE(cl().add_string(&string->str, 0, 1, 1.0) == 0);
      const bdsm::Term row[2] = {{cl().bank_port(0, 3), 1.0}, {cl().bank_port(1, 44), -1.0}};
      REQUIRE(cl().add_spring_damper(row, 2e4, 1.5) == 0);
      REQUIRE(cl().prepare() == bdsm::Status::ok);
    }
    Cluster& cl() { return oc->cluster; }
  };
  Scene serial, job;
  bdsm::rt::SerialExecutor ex;
  REQUIRE(job.cl().bind_executor<bdsm::rt::SerialSync>(ex) == bdsm::Status::ok);
  constexpr int kBlock = 32;
  bool same = true;
  for (int k = 0; k < 20 * kBlock; k += kBlock) {
    for (int i = 0; i < kBlock; ++i) {
      if (i % 3 == 0)
        for (const int p : {0, 7, 31, 32, 49}) {
          const double e = 0.02 * std::sin(0.37 * (k + i) + p);
          serial.cl().external_bank_effort(1, p, e);
          REQUIRE(job.cl().stage_bank_effort(i, 1, p, e) == bdsm::Status::ok);
        }
      serial.cl().step();
    }
    REQUIRE(ex.begin_block(static_cast<std::uint64_t>(k) + 1, 1) == bdsm::Status::ok);
    REQUIRE(job.cl().run_job<false>(kBlock, 1) == bdsm::Status::ok);
    ex.end_block();
    same = same && same_state(serial.plate.bank, job.plate.bank) &&
           same_state(serial.board.bank, job.board.bank) &&
           same_state(serial.string->str.bank(), job.string->str.bank());
  }
  CHECK(serial.plate.bank.energy() > 0.0);
  CHECK(same);
  job.cl().unbind_executor();
}

// ===========================================================================================================
// Banks beside each other
// ===========================================================================================================

namespace {

/// A bank with modes and weights of its own, made from its number.
std::unique_ptr<bdsmtest::OwnedBank<double>> some_bank(int modes, int ports, int number) {
  auto b = std::make_unique<bdsmtest::OwnedBank<double>>(modes, ports, kFs);
  REQUIRE(b->bank.initialized());
  for (int n = 0; n < modes; ++n) {
    bdsm::ModeCoeffs c;
    REQUIRE(bdsm::design_resonant_mode(70.0 * (n + 1) + 9.0 * number, 5.0, 0.2, kFs, c) == bdsm::Status::ok);
    b->bank.set_mode(n, c);
    for (int p = 0; p < ports; ++p) b->bank.set_weight(p, n, std::sin(0.7 * (p + 1) * (n + 1) + number));
  }
  b->bank.prepare();
  return b;
}

/// The bank as it was made, but with these many ports: the same object, initialized in another arena, and
/// prepared unless told otherwise.
void remake(bdsmtest::OwnedBank<double>& b, int modes, int ports, bool prepared = true) {
  b.arena = std::make_unique<bdsm::HeapArena>(Bank::required_bytes(modes, ports));
  REQUIRE(b.bank.init(*b.arena, modes, ports, kFs) == bdsm::Status::ok);
  if (prepared) b.bank.prepare();
}

}  // namespace

// Claim: a known effort reaches the port it was given to and no other, whatever banks stand beside it.
// Method: seven banks of 1 to 100 ports, wide ones between narrow ones, in one cluster; an effort of its own
// on every port of every bank, every sample; each bank against a twin stepped alone with the same efforts,
// bit for bit.
TEST_CASE("wide board: every bank meets its own efforts only", "[wide][cluster]") {
  const int ports[] = {5, 40, 32, 100, 1, 33, 7};
  std::vector<std::unique_ptr<bdsmtest::OwnedBank<double>>> in, alone;
  Cluster::Capacity c;
  c.banks = 7;
  c.strings = c.ports = c.junctions = c.contacts = c.terms = c.host_ports = 0;
  c.wide_ports = 40 + 100 + 33;
  bdsmtest::OwnedCluster<double> oc(c, kFs);
  for (int b = 0; b < 7; ++b) {
    in.push_back(some_bank(6, ports[b], b));
    alone.push_back(some_bank(6, ports[b], b));
    REQUIRE(oc.cluster.add_bank(&in.back()->bank) == b);
  }
  REQUIRE(oc.cluster.prepare() == bdsm::Status::ok);
  bool same = true;
  for (int k = 0; k < 200; ++k) {
    for (std::size_t b = 0; b < 7; ++b) {
      std::vector<double> e;
      for (int p = 0; p < ports[b]; ++p) {
        e.push_back(std::sin(0.3 * k + 1.7 * p + 11.0 * static_cast<double>(b)));
        oc.cluster.external_bank_effort(static_cast<int>(b), p, e.back());
      }
      const std::vector<double> none(e.size(), 0.0);
      alone[b]->bank.free_pass(e.data());
      alone[b]->bank.apply(none.data());
    }
    oc.cluster.step();
    for (std::size_t b = 0; b < 7; ++b)
      for (int p = 0; p < ports[b]; ++p)
        same = same && in[b]->bank.flow_end(p) == alone[b]->bank.flow_end(p) &&
               in[b]->bank.position(p % 6) == alone[b]->bank.position(p % 6);
  }
  CHECK(same);
}

// Claim: a cluster takes a wide bank only into room that was made for it, and notices a bank that has been
// made again and no longer fits. Method: capacities without room, with too little, with just enough; a count
// that is no count; banks made again with more ports, and with fewer.
TEST_CASE("wide board: room is asked for, and checked", "[wide][cluster]") {
  Cluster::Capacity c;
  c.banks = 4;
  c.strings = c.ports = c.junctions = c.contacts = c.terms = c.host_ports = 0;
  CHECK(Cluster::capacity_fits(c));
  c.wide_ports = -1;
  CHECK_FALSE(Cluster::capacity_fits(c));
  c.wide_ports = Cluster::kMaxWidePorts + 1;
  CHECK_FALSE(Cluster::capacity_fits(c));
  const auto narrow = some_bank(3, Bank::kMaxPorts, 1), wide = some_bank(3, 50, 2),
             other = some_bank(3, 40, 3);
  {
    c.wide_ports = 0;
    bdsmtest::OwnedCluster<double> oc(c, kFs);
    CHECK(oc.cluster.add_bank(&wide->bank) == -1);
    CHECK(oc.cluster.add_bank(&narrow->bank) == 0);  // and the refusal has used nothing up
    CHECK(oc.cluster.prepare() == bdsm::Status::ok);
  }
  c.wide_ports = 90;
  bdsmtest::OwnedCluster<double> oc(c, kFs);
  CHECK(oc.arena->used() == Cluster::required_bytes(c));
  REQUIRE(oc.cluster.add_bank(&wide->bank) == 0);
  REQUIRE(oc.cluster.add_bank(&narrow->bank) == 1);
  REQUIRE(oc.cluster.add_bank(&other->bank) == 2);
  const auto late = some_bank(3, 33, 4);
  CHECK(oc.cluster.add_bank(&late->bank) == -1);
  CHECK(oc.cluster.prepare() == bdsm::Status::ok);
  // Made again with more ports: past the next bank's row, past the end, or past a narrow bank's 32 slots.
  remake(*wide, 3, 51);
  CHECK(oc.cluster.prepare() == bdsm::Status::invalid_argument);
  remake(*wide, 3, 50);
  remake(*other, 3, 41);
  CHECK(oc.cluster.prepare() == bdsm::Status::invalid_argument);
  remake(*other, 3, 40);
  remake(*narrow, 3, 33);
  CHECK(oc.cluster.prepare() == bdsm::Status::invalid_argument);
  // With fewer: every row still holds its bank.
  remake(*narrow, 3, 2);
  remake(*wide, 3, 8);
  CHECK(oc.cluster.prepare() == bdsm::Status::ok);
}

// Claim: a part made anew with other ports than it had when it was added is refused wherever the cluster
// would work with it, and nothing is read or written past an end: by prepare(), by the calls that rebuild the
// host without it, and by the staging of a job's efforts. (Run under the address sanitizer in CI.) Method: a
// board with a string on its last port and a spring beside it, a free bank; each part in turn made anew, the
// calls tried, and the part put back.
TEST_CASE("wide board: a part made anew that no longer fits is refused", "[wide][cluster]") {
  const auto board = some_bank(4, 5, 1), free = some_bank(3, 4, 2);
  const bdsm::StringPhysics ph = bdsmtest::plan::string_at(110.0, 6);
  const int modes = bdsm::string_mode_count(ph, kFs);
  bdsmtest::OwnedString<double> string(modes, 1, kFs);
  const double pos[1] = {0.13};
  const auto configure = [&] { return bdsm::configure_cb_string(string.str, ph, pos); };
  REQUIRE(configure() == bdsm::Status::ok);
  Cluster::Capacity c;
  c.banks = 2;
  c.strings = c.junctions = 1;
  c.ports = c.terms = c.host_ports = 2;
  c.contacts = 0;
  bdsmtest::OwnedCluster<double> oc(c, kFs);
  Cluster& cl = oc.cluster;
  REQUIRE((cl.add_bank(&board->bank) == 0 && cl.add_bank(&free->bank) == 1));
  REQUIRE(cl.add_string(&string.str, 0, 4, 1.0) == 0);
  const bdsm::Term row[2] = {{cl.bank_port(0, 0), 1.0}, {cl.bank_port(1, 3), -1.0}};
  REQUIRE(cl.add_spring_damper(row, 2e4, 1.5) == 0);
  REQUIRE(cl.prepare() == bdsm::Status::ok);
  // The board with more ports than its row has slots: the calls that would rebuild the host from it.
  remake(*board, 4, 1000);
  CHECK(cl.stage_bank_effort(0, 0, 999, 1.0) == bdsm::Status::invalid_argument);
  CHECK(cl.stage_bank_effort(0, 0, 32, 1.0) == bdsm::Status::invalid_argument);
  CHECK(cl.refresh_hosts() == bdsm::Status::invalid_argument);
  CHECK_FALSE(cl.prepared());
  CHECK(cl.prepare() == bdsm::Status::invalid_argument);
  remake(*board, 4, 5);
  REQUIRE(cl.prepare() == bdsm::Status::ok);
  remake(*board, 4, 1000, false);  // unprepared, which makes a host update rebuild the host
  REQUIRE(cl.stage_string_update(0) == bdsm::Status::ok);
  CHECK(cl.apply_host_updates() == bdsm::Status::invalid_argument);
  // With fewer: the string's port is gone, then the spring's on the free bank.
  remake(*board, 4, 4);
  CHECK(cl.prepare() == bdsm::Status::invalid_argument);
  remake(*board, 4, 5);
  remake(*free, 3, 3);
  CHECK(cl.prepare() == bdsm::Status::invalid_argument);
  remake(*free, 3, 4);
  REQUIRE(cl.prepare() == bdsm::Status::ok);
  // The string's own bank, behind the string's back.
  bdsm::HeapArena more(Bank::required_bytes(modes, 40));
  REQUIRE(string.str.bank().init(more, modes, 40, kFs) == bdsm::Status::ok);
  CHECK(cl.prepare() == bdsm::Status::invalid_argument);
}

// Claim: a sub-stepped group takes no hammer with more than 32 ports, whose efforts its rows have no room
// for, and no part that has been made anew with other ports. Method: a key's group (a board of one mode, a
// string and a hammer in two small steps) with a hammer of 32 ports and one of 40, which its own cluster has
// room for; then the hammer made anew without the port that the felt pushes, and as it was; then the string's
// bank made anew. The hammer is a part of the group's own cluster alone, and prepare() says so before it has
// changed anything.
TEST_CASE("wide board: a sub-stepped key takes no wide hammer", "[wide][cluster]") {
  for (const int ports : {32, 40}) {
    constexpr int kSmall = 2;
    const bdsm::StringPhysics ph = bdsmtest::plan::string_at(110.0, 6);
    const int modes = bdsm::string_mode_count(ph, kFs);
    const auto board = some_bank(1, 1, 1);
    Bank hammer;
    std::vector<std::unique_ptr<bdsm::HeapArena>> memory;  // the hammer's, one for each time it is made
    bdsm::ModeCoeffs body;
    REQUIRE(bdsm::design_rigid_body(8e-3, kSmall * kFs, body) == bdsm::Status::ok);
    const auto make_hammer = [&](int with) {
      memory.push_back(std::make_unique<bdsm::HeapArena>(Bank::required_bytes(1, with)));
      REQUIRE(hammer.init(*memory.back(), 1, with, kSmall * kFs) == bdsm::Status::ok);
      hammer.set_mode(0, body);
      for (int p = 0; p < with; ++p) hammer.set_weight(p, 0, 1.0);
      hammer.prepare();
    };
    make_hammer(ports);
    bdsmtest::OwnedString<double> string(modes, 1, kSmall * kFs);
    const double pos[1] = {0.12};
    REQUIRE(bdsm::configure_cb_string(string.str, ph, pos) == bdsm::Status::ok);
    Cluster::Capacity outer, inner;
    outer.banks = outer.strings = outer.host_ports = outer.substep_groups = 1;
    outer.ports = outer.junctions = outer.contacts = outer.terms = 0;
    inner.banks = inner.strings = inner.contacts = 1;
    inner.ports = inner.terms = 2;
    inner.junctions = inner.host_ports = 0;
    inner.wide_ports = 40;
    bdsmtest::OwnedCluster<double> host(outer, kFs), fast(inner, kSmall * kFs);
    bdsm::HeapArena arena(bdsm::SubstepGroup<double>::required_bytes(modes, kSmall));
    bdsm::SubstepGroup<double> group;
    REQUIRE(group.init(arena, &fast.cluster, kSmall, modes, 0) == bdsm::Status::ok);
    REQUIRE(host.cluster.add_bank(&board->bank) == 0);
    REQUIRE(fast.cluster.add_bank(&hammer) == 0);
    REQUIRE(fast.cluster.add_string(&string.str) == 0);
    const bdsm::Term row[2] = {{fast.cluster.bank_port(0, 1), 1.0}, {fast.cluster.string_port(0, 0), -1.0}};
    bdsm::ContactLaw law;
    law.k = 4e9;
    law.alpha = 2.5;
    REQUIRE(fast.cluster.add_contact(row, law) == 0);
    REQUIRE(host.cluster.add_substep_group(&group) == 0);
    REQUIRE(host.cluster.add_substep_string(0, 0, 0, 0, 1.0) == 0);
    CHECK(host.cluster.prepare() == (ports == 32 ? bdsm::Status::ok : bdsm::Status::invalid_argument));
    if (ports != 32) continue;
    make_hammer(1);
    remake(*board, 1, 1, false);
    CHECK(host.cluster.prepare() == bdsm::Status::invalid_argument);
    CHECK_FALSE(board->bank.prepared());  // refused before anything was changed
    make_hammer(2);
    REQUIRE(host.cluster.prepare() == bdsm::Status::ok);
    bdsm::HeapArena more(Bank::required_bytes(modes, 40));
    REQUIRE(string.str.bank().init(more, modes, 40, kSmall * kFs) == bdsm::Status::ok);
    CHECK(host.cluster.prepare() == bdsm::Status::invalid_argument);
  }
}
