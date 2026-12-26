// T5: real-time safety. Zero heap allocations inside the per-sample functions, checked
// with a global operator new hook (rt_probe.cpp's; test_rt_probe.cpp checks it per thread).
// The rtsan preset runs the same tests under RealtimeSanitizer, which aborts on any
// allocation, lock or syscall inside a [[clang::nonblocking]] function.
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <memory>
#include <new>
#include <span>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/assemblies/board_standin.hpp"
#include "bdsm/assemblies/bridge_key.hpp"
#include "bdsm/assemblies/case_bank.hpp"
#include "bdsm/assemblies/case_noise.hpp"
#include "bdsm/assemblies/fdn_drive.hpp"
#include "bdsm/assemblies/full_board.hpp"
#include "bdsm/assemblies/key_chord.hpp"
#include "bdsm/assemblies/piano.hpp"
#include "bdsm/assemblies/piano_spec.hpp"
#include "bdsm/assemblies/piano_tables.hpp"
#include "bdsm/assemblies/string_key.hpp"
#include "bdsm/assemblies/substep_table.hpp"
#include "bdsm/control/control_layer.hpp"
#include "bdsm/control/control_spec.hpp"
#include "bdsm/engine/piano_params.hpp"
#include "bdsm/engine/stub_piano.hpp"
#include "bdsm/junctions/cluster.hpp"
#include "bdsm/output/safety_limiter.hpp"
#include "bdsm/resonators/fdn_tail.hpp"
#include "bdsm/resonators/string_layout.hpp"
#include "bdsm/resonators/string_modes.hpp"
#include "bdsm/tables/mode_table.hpp"

#include "control_util.hpp"
#include "made_piano_board.hpp"
#include "rt_probe.hpp"
#include "test_util.hpp"

// T5's hook is rt_probe.cpp's (linked in): one hook for every test binary and every participant.
using bdsmtest::rt::g_allocs;
using bdsmtest::rt::g_watch;

TEST_CASE("T5 no allocation in bank, string and cluster processing", "[rt][T5]") {
  const double fs = 48000.0;
  // A representative cluster: a two-port board hosting two CB strings, a hammer with a
  // contact on both, a plate joined rigidly to board port 1 and by a spring-damper to
  // board port 0 (a linear junction on the strings' host port).
  bdsmtest::OwnedBank<bdsm::sample_t> board(8, 2, fs), hammer(1, 1, fs), plate(6, 1, fs);
  for (int n = 0; n < 8; ++n) {
    bdsm::ModeCoeffs c;
    REQUIRE(bdsm::design_resonant_mode(80.0 * (n + 1), 20.0, 0.3, fs, c) == bdsm::Status::ok);
    board.bank.set_mode(n, c);
    board.bank.set_weight(0, n, 1.0);
    board.bank.set_weight(1, n, std::cos(0.9 * n));
  }
  for (int n = 0; n < 6; ++n) {
    bdsm::ModeCoeffs c;
    REQUIRE(bdsm::design_resonant_mode(300.0 * (n + 1), 10.0, 0.05, fs, c) == bdsm::Status::ok);
    plate.bank.set_mode(n, c);
    plate.bank.set_weight(0, n, 1.0);
  }
  bdsm::ModeCoeffs hc;
  REQUIRE(bdsm::design_rigid_body(0.008, fs, hc) == bdsm::Status::ok);
  hammer.bank.set_mode(0, hc);
  hammer.bank.set_weight(0, 0, 1.0);
  bdsm::StringPhysics sp;
  sp.tension_n = bdsm::string_tension_for_f0(sp, 261.6);
  bdsmtest::OwnedString<bdsm::sample_t> sv(bdsm::string_mode_count(sp, fs), 1, fs),
      sh(bdsm::string_mode_count(sp, fs), 1, fs);
  const double pos[1] = {0.125};
  REQUIRE(bdsm::configure_cb_string(sv.str, sp, pos) == bdsm::Status::ok);
  REQUIRE(bdsm::configure_cb_string(sh.str, sp, pos) == bdsm::Status::ok);

  bdsmtest::OwnedCluster<bdsm::sample_t> oc(
      {.banks = 3, .strings = 2, .ports = 6, .junctions = 2, .contacts = 1, .terms = 12, .host_ports = 4},
      fs);
  auto& cl = oc.cluster;
  const int ib = cl.add_bank(&board.bank), ih = cl.add_bank(&hammer.bank), ip = cl.add_bank(&plate.bank);
  const int s0 = cl.add_string(&sv.str, ib, 0, 1.0), s1 = cl.add_string(&sh.str, ib, 0, std::sqrt(0.1));
  const int ph = cl.bank_port(ih, 0), pv = cl.string_port(s0, 0), pz = cl.string_port(s1, 0);
  const int pb0 = cl.bank_port(ib, 0), pb1 = cl.bank_port(ib, 1), pp0 = cl.bank_port(ip, 0);
  const bdsm::Term contact[3] = {{ph, 1.0}, {pv, -0.9986}, {pz, -0.0526}};
  REQUIRE(cl.add_contact(contact, bdsm::ContactLaw::from_reference(130.0, 1e-3, 2.6, 0.1)) == 0);
  const bdsm::Term rigid[2] = {{pb1, 1.0}, {pp0, -1.0}};
  REQUIRE(cl.add_rigid(rigid) >= 0);
  const bdsm::Term spring[2] = {{pb0, 1.0}, {pp0, -1.0}};
  const int js = cl.add_spring_damper(spring, 2.0e4, 5.0);
  REQUIRE(js >= 0);
  REQUIRE(cl.prepare() == bdsm::Status::ok);
  hammer.bank.set_state(0, 0.0, 3.0);  // hammer flying at 3 m/s, touching the string

  g_allocs = 0;
  g_watch = true;
  double max_extension = 0.0;
  for (int k = 0; k < 20000; ++k) {
    if (k % 4096 == 0) cl.external_bank_effort(ib, 1, 0.1);
    cl.step<false>();
    if (k % 1000 == 0) cl.step<true>();
    max_extension = std::fmax(max_extension, std::fabs(cl.junction_extension(js)));
  }
  g_watch = false;
  CHECK(g_allocs.load() == 0);
  CHECK(cl.newton_iterations() > 0);  // the contact was exercised
  CHECK(cl.newton_failures() == 0);
  CHECK(max_extension > 0.0);  // and so was the spring-damper
}

namespace {
// A commit hook for the host update service: string s swaps between two precomputed mode sets
// (a loss-only damper) and is re-prepared.
struct ToggleModes {
  bdsm::CBString<bdsm::sample_t>* str[2] = {nullptr, nullptr};
  bdsm::ModeCoeffs sets[2][2][128];  // [string][state][mode]
  int state[2] = {0, 0};
  static void commit(void* ctx, int s) noexcept BDSM_NONBLOCKING {
    auto* t = static_cast<ToggleModes*>(ctx);
    t->state[s] = 1 - t->state[s];
    for (int n = 0; n < t->str[s]->bank().modes(); ++n)
      t->str[s]->bank().set_mode(n, t->sets[s][t->state[s]][n]);
    (void)t->str[s]->prepare();
  }
};
}  // namespace

// ADR-0002 3.7 (step A2): the host update service on the audio thread. Staging values and hook
// changes, updates at control ticks inside step() and at once (the note-on lift), on every path
// (Sherman-Morrison, Woodbury, refactor, a row class change), with a junction on a host row and a
// hammer in contact (stale contact rows evaluated on demand and stored when they can close).
TEST_CASE("T5 no allocation in the host update service", "[rt][T5][A2]") {
  const double fs = 48000.0;
  bdsmtest::OwnedBank<bdsm::sample_t> board(12, 3, fs), hammer(1, 1, fs), plate(6, 1, fs);
  for (int n = 0; n < 12; ++n) {
    bdsm::ModeCoeffs c;
    REQUIRE(bdsm::design_resonant_mode(80.0 * (n + 1), 20.0, 0.3, fs, c) == bdsm::Status::ok);
    board.bank.set_mode(n, c);
    for (int p = 0; p < 3; ++p) board.bank.set_weight(p, n, std::cos(0.9 * n + 1.3 * p));
  }
  for (int n = 0; n < 6; ++n) {
    bdsm::ModeCoeffs c;
    REQUIRE(bdsm::design_resonant_mode(300.0 * (n + 1), 10.0, 0.05, fs, c) == bdsm::Status::ok);
    plate.bank.set_mode(n, c);
    plate.bank.set_weight(0, n, 1.0);
  }
  bdsm::ModeCoeffs hc;
  REQUIRE(bdsm::design_rigid_body(0.008, fs, hc) == bdsm::Status::ok);
  hammer.bank.set_mode(0, hc);
  hammer.bank.set_weight(0, 0, 1.0);
  bdsm::StringPhysics sp;
  sp.max_modes = 64;
  sp.tension_n = bdsm::string_tension_for_f0(sp, 261.6);
  const int modes = bdsm::string_mode_count(sp, fs);
  REQUIRE(modes <= 128);
  bdsmtest::OwnedString<bdsm::sample_t> s0(modes, 1, fs), s1(modes, 1, fs);
  const double pos[1] = {0.125};
  REQUIRE(bdsm::configure_cb_string(s0.str, sp, pos) == bdsm::Status::ok);
  REQUIRE(bdsm::configure_cb_string(s1.str, sp, pos) == bdsm::Status::ok);
  auto toggle = std::make_unique<ToggleModes>();
  toggle->str[0] = &s0.str;
  toggle->str[1] = &s1.str;
  const double m = 0.5 * bdsm::string_mu(sp) * sp.length_m;
  for (int s = 0; s < 2; ++s)
    for (int n = 0; n < modes; ++n) {
      bdsm::ModeCoeffs& c0 = toggle->sets[s][0][n];
      REQUIRE(bdsm::design_resonant_mode(bdsm::string_mode_freq(sp, n + 1),
                                         bdsm::string_mode_decay(sp, n + 1), m, fs, c0) == bdsm::Status::ok);
      REQUIRE(bdsm::design_bilinear_mode(c0.mass, c0.damping + 0.5 * c0.mass, c0.stiffness, fs,
                                         toggle->sets[s][1][n]) == bdsm::Status::ok);
    }
  bdsmtest::OwnedCluster<bdsm::sample_t> oc(
      {.banks = 3, .strings = 2, .ports = 4, .junctions = 1, .contacts = 1, .terms = 4, .host_ports = 3}, fs);
  auto& cl = oc.cluster;
  const int ib = cl.add_bank(&board.bank), ih = cl.add_bank(&hammer.bank), ip = cl.add_bank(&plate.bank);
  REQUIRE(cl.add_string(&s0.str, ib, 0, 1.0) == 0);
  REQUIRE(cl.add_string(&s1.str, ib, 1, 0.7) == 1);
  const bdsm::Term contact[2] = {{cl.bank_port(ih, 0), 1.0}, {cl.string_port(0, 0), -1.0}};
  REQUIRE(cl.add_contact(contact, bdsm::ContactLaw::from_reference(130.0, 1e-3, 2.6, 0.1)) == 0);
  const bdsm::Term spring[2] = {{cl.bank_port(ib, 2), 1.0}, {cl.bank_port(ip, 0), -1.0}};
  REQUIRE(cl.add_spring_damper(spring, 2.0e4, 5.0) >= 0);
  REQUIRE(cl.prepare() == bdsm::Status::ok);
  cl.set_string_commit_hook(&ToggleModes::commit, toggle.get());
  cl.set_contact_compression(0, -2e-4);

  const bdsm::HostUpdateMethod paths[] = {bdsm::HostUpdateMethod::automatic, bdsm::HostUpdateMethod::rank_one,
                                          bdsm::HostUpdateMethod::woodbury, bdsm::HostUpdateMethod::rebuild};
  g_allocs = 0;
  g_watch = true;
  int updates = 0;
  for (int k = 0; k < 20000; ++k) {
    cl.set_host_update_method(paths[(k / 2000) % 4]);
    if (k % 2000 == 100) hammer.bank.set_state(0, 0.0, 2.0);  // a strike: the contact closes
    if (k % 97 == 5) (void)cl.stage_string_update(k % 2);     // applied at the next tick
    if (k % 211 == 7) (void)cl.set_string_impedance(1, s1.str.Z() * 1.25);
    if (k % 211 == 8) (void)cl.set_string_impedance(1, s1.str.Z() / 1.25);
    if (k % 1000 == 500) {  // a lift at an event sample
      (void)cl.stage_string_update(0);
      (void)cl.stage_string_update(1);
      REQUIRE(cl.apply_host_updates<true>() == bdsm::Status::ok);
    }
    const std::int64_t before = cl.last_host_update().sample;
    if (k % 1000 == 0)
      cl.step<true>();
    else
      cl.step<false>();
    updates += cl.last_host_update().sample != before ? 1 : 0;
  }
  g_watch = false;
  CHECK(g_allocs.load() == 0);
  CHECK(cl.prepared());
  CHECK(updates > 100);
  CHECK(cl.newton_iterations() > 0);
  CHECK(cl.newton_failures() == 0);
}

// The StringLayout run kernels on the audio thread's path: strings with one interior port (the
// fused pass) and two (the two-pass form) in one layout, on a two-port host, with a hammer
// contact, external string efforts and audited steps.
TEST_CASE("T5 no allocation in the StringLayout run kernels", "[rt][T5][layout]") {
  const double fs = 48000.0;
  bdsmtest::OwnedBank<bdsm::sample_t> board(8, 2, fs), hammer(1, 1, fs);
  for (int n = 0; n < 8; ++n) {
    bdsm::ModeCoeffs c;
    REQUIRE(bdsm::design_resonant_mode(80.0 * (n + 1), 20.0, 0.3, fs, c) == bdsm::Status::ok);
    board.bank.set_mode(n, c);
    board.bank.set_weight(0, n, 1.0);
    board.bank.set_weight(1, n, std::cos(0.9 * n));
  }
  bdsm::ModeCoeffs hc;
  REQUIRE(bdsm::design_rigid_body(0.008, fs, hc) == bdsm::Status::ok);
  hammer.bank.set_mode(0, hc);
  hammer.bank.set_weight(0, 0, 1.0);
  constexpr int kStrings = 6;
  bdsm::StringPhysics sp[kStrings];
  bdsm::StringLayout<bdsm::sample_t>::Capacity lcap{kStrings, 0, 3};
  for (int i = 0; i < kStrings; ++i) {
    sp[i].tension_n = bdsm::string_tension_for_f0(sp[i], 110.0 * (1.0 + 0.3 * i));
    lcap.modes += bdsm::string_mode_count(sp[i], fs);
  }
  bdsm::HeapArena larena(bdsm::StringLayout<bdsm::sample_t>::required_bytes(lcap));
  bdsm::StringLayout<bdsm::sample_t> layout;
  REQUIRE(layout.init(larena, lcap) == bdsm::Status::ok);
  bdsm::CBString<bdsm::sample_t> strings[kStrings];
  for (int i = 0; i < kStrings; ++i) {
    const int interior = i < 3 ? 1 : 2;
    REQUIRE(strings[i].init(layout, bdsm::string_mode_count(sp[i], fs), interior, fs) == bdsm::Status::ok);
    const double pos[2] = {0.125, 0.37};
    REQUIRE(bdsm::configure_cb_string(strings[i], sp[i], std::span<const double>(pos, interior)) ==
            bdsm::Status::ok);
  }
  bdsmtest::OwnedCluster<bdsm::sample_t> oc({.banks = 2,
                                             .strings = kStrings,
                                             .ports = 4,
                                             .junctions = 0,
                                             .contacts = 2,
                                             .terms = 8,
                                             .host_ports = 2},
                                            fs);
  auto& cl = oc.cluster;
  const int ib = cl.add_bank(&board.bank), ih = cl.add_bank(&hammer.bank);
  for (int i = 0; i < kStrings; ++i)
    REQUIRE(cl.add_string(&strings[i], ib, i % 2, i % 2 == 0 ? 1.0 : 0.3) == i);
  const int ph = cl.bank_port(ih, 0);
  for (const int s : {0, 4}) {
    const bdsm::Term row[2] = {{ph, 1.0}, {cl.string_port(s, 0), -1.0}};
    REQUIRE(cl.add_contact(row, bdsm::ContactLaw::from_reference(130.0, 1e-3, 2.6, 0.1)) >= 0);
  }
  REQUIRE(cl.prepare() == bdsm::Status::ok);
  REQUIRE(cl.string_runs() == 2);  // the one-port strings fused, the two-port ones in two passes
  hammer.bank.set_state(0, 0.0, 3.0);

  g_allocs = 0;
  g_watch = true;
  for (int k = 0; k < 20000; ++k) {
    if (k % 997 == 5) cl.external_string_effort(k % kStrings, 0, 0.01);
    if (k % 1000 == 0)
      cl.step<true>();
    else
      cl.step<false>();
  }
  g_watch = false;
  CHECK(g_allocs.load() == 0);
  CHECK(cl.newton_iterations() > 0);  // the contacts were exercised
  CHECK(cl.newton_failures() == 0);
}

// The M2 key on the audio thread's path: note-on strikes (one while the strings still
// ring), process<false> with every telemetry tap, then an audited process<true>. Building
// the key allocates (HeapArena) and is not watched.
TEST_CASE("T5 no allocation in the M2 key: strikes, process and telemetry", "[rt][T5]") {
  const double fs = 48000.0;
  bdsm::StringKeySpec spec = bdsm::default_piano_key(60, fs);
  spec.unison = 3;  // three contacts: the multi-contact sweep runs
  bdsm::HeapArena arena(bdsm::StringKey<bdsm::sample_t>::required_bytes(spec));
  auto key = std::make_unique<bdsm::StringKey<bdsm::sample_t>>();
  REQUIRE(key->init(arena, spec) == bdsm::Status::ok);

  constexpr int kBlock = 48;
  constexpr float kUnwritten = std::numeric_limits<float>::quiet_NaN();
  float out[kBlock], force[kBlock], compression[kBlock], hammer_velocity[kBlock], iterations[kBlock],
      board_velocity[kBlock], bridge_force[kBlock], pickup[kBlock];
  double energy[kBlock], balance_error[kBlock];
  float* const taps[] = {out,        force,          compression,  hammer_velocity,
                         iterations, board_velocity, bridge_force, pickup};
  // Every block starts from NaN-filled buffers and is checked right after it renders, so a
  // tap that skips a sample, or a whole block, leaves a NaN behind.
  const auto unwrite = [&] {
    for (float* t : taps) std::fill(t, t + kBlock, kUnwritten);
    std::fill(energy, energy + kBlock, static_cast<double>(kUnwritten));
    std::fill(balance_error, balance_error + kBlock, static_cast<double>(kUnwritten));
  };
  // balance_error is written by audited blocks only.
  const auto all_written = [&](bool audited) {
    for (const float* t : taps)
      for (int k = 0; k < kBlock; ++k)
        if (std::isnan(t[k])) return false;
    for (int k = 0; k < kBlock; ++k)
      if (std::isnan(energy[k]) || (audited && std::isnan(balance_error[k]))) return false;
    return true;
  };
  const bdsm::KeyTelemetry tel{.force = force,
                               .compression = compression,
                               .hammer_velocity = hammer_velocity,
                               .iterations = iterations,
                               .board_velocity = board_velocity,
                               .bridge_force = bridge_force,
                               .pickup = pickup,
                               .energy = energy,
                               .balance_error = balance_error};
  const int blocks = static_cast<int>(fs) / kBlock;  // 1 s

  g_allocs = 0;
  g_watch = true;
  float peak_force[2] = {0.0f, 0.0f};  // before and after the restrike
  int unwritten_blocks = 0;            // blocks in which some tap missed a sample
  key->strike_velocity(100.0);
  for (int b = 0; b < blocks; ++b) {
    if (b == blocks / 2) key->strike_velocity(80.0);  // restrike while the strings ring
    unwrite();
    key->process<false>(out, kBlock, &tel);
    unwritten_blocks += all_written(false) ? 0 : 1;
    float& peak = peak_force[b < blocks / 2 ? 0 : 1];
    for (int k = 0; k < kBlock; ++k) peak = std::fmax(peak, force[k]);
  }
  unwrite();
  key->process<true>(out, kBlock, &tel);
  unwritten_blocks += all_written(true) ? 0 : 1;
  g_watch = false;

  CHECK(g_allocs.load() == 0);
  CHECK(key->newton_iterations() > 0);
  CHECK(key->newton_failures() == 0);
  CHECK(peak_force[0] > 0.0f);  // both strikes reached the strings
  CHECK(peak_force[1] > 0.0f);
  CHECK(unwritten_blocks == 0);  // every tap was written on every sample of every block
}

// Sub-stepped keys (ADR-0002 section 6, step A6): idle maps, runs, reruns with warm starts,
// superposition, restrikes in contact, the audit, and a chord of sub-stepped and host-rate keys
// on one two-axis bridge whose passes re-solve the host-rate contacts.
TEST_CASE("T5 no allocation in sub-stepped keys and chords", "[rt][T5][substep]") {
  const double fs = 48000.0;
  bdsm::StringKeySpec spec = bdsm::default_piano_key(96, fs);
  spec.unison = 3;
  spec.substeps = 4;
  bdsm::HeapArena arena(bdsm::StringKey<bdsm::sample_t>::required_bytes(spec));
  auto key = std::make_unique<bdsm::StringKey<bdsm::sample_t>>();
  REQUIRE(key->init(arena, spec) == bdsm::Status::ok);
  bdsm::KeyChordSpec cs;
  cs.fs = fs;
  cs.keys = 3;
  const int notes[3] = {84, 96, 103};
  for (int k = 0; k < 3; ++k) {
    cs.key[k] = bdsm::default_piano_key(notes[k], fs);
    cs.key[k].substeps = k == 0 ? 0 : 3;
    cs.key[k].added_partial = false;  // so that there are passes
    cs.segment[k] = 14;               // one segment: the passes re-solve the host-rate key's contacts
  }
  bdsm::HeapArena chord_arena(bdsm::KeyChord<bdsm::sample_t>::required_bytes(cs));
  auto chord = std::make_unique<bdsm::KeyChord<bdsm::sample_t>>();
  REQUIRE(chord->init(chord_arena, cs) == bdsm::Status::ok);
  float out[48];
  float force[48];
  const bdsm::KeyTelemetry tel{.force = force};
  g_allocs = 0;
  g_watch = true;
  key->strike_velocity(127.0);
  for (int b = 0; b < 400; ++b) {
    if (b == 1) key->strike_velocity(90.0);  // a restrike in contact
    if (b == 200) key->strike_velocity(127.0);
    if (b % 2 == 0)
      key->process<false>(out, 48, &tel);
    else
      key->process<true>(out, 48, &tel);
  }
  for (int k = 0; k < 3; ++k) chord->strike_velocity(k, 127.0);
  for (int b = 0; b < 200; ++b) {
    if (b % 2 == 0)
      chord->process<false>(out, 48);
    else
      chord->process<true>(out, 48);
  }
  g_watch = false;
  CHECK(g_allocs.load() == 0);
  CHECK(key->cluster().substep_group(0).runs() > 0);
  CHECK(chord->group(1).runs() > 0);
  CHECK(chord->cluster().substep_max_solves() > 1);
}

// Dampers on sub-stepped keys (substep.hpp): the collapsed coupled map on the idle path, the
// dashpot in the fast cluster's runs, the DamperDriver's commits at ticks and at a note-on sample
// (the group's c-dependent tables, Z^(K) into the host row, the fast contact matrices rebuilt, the
// active tables at the next run), release ramps through the contact, a restrike, half-pedal holds,
// audited and unaudited steps: no allocation. Also the host rate's damped key (StringKey's damper).
TEST_CASE("T5 no allocation in damped sub-stepped keys: the coupled map, runs and commits",
          "[rt][T5][substep]") {
  const double fs = 48000.0;
  for (int K : {0, 2, 4}) {
    bdsm::StringKeySpec spec = bdsm::default_piano_key(60, fs);
    spec.unison = 3;
    spec.substeps = K;
    spec.damper = bdsm::default_piano_damper(60);
    bdsm::HeapArena arena(bdsm::StringKey<bdsm::sample_t>::required_bytes(spec));
    auto key = std::make_unique<bdsm::StringKey<bdsm::sample_t>>();
    REQUIRE(key->init(arena, spec) == bdsm::Status::ok);
    float out[16];
    g_allocs = 0;
    g_watch = true;
    for (int b = 0; b < 600; ++b) {
      const int n = 16 * b;
      if (b == 10) {  // a note-on: the lift at its sample, then the throw
        (void)key->damper().lift_now(0);
        key->strike_velocity(127.0);
      }
      if (b == 12) key->strike_velocity(90.0);        // a restrike in contact
      if (n >= 192 && n % bdsm::kControlPeriod == 0)  // a ramp through the contact's end, then half-pedal
        (void)key->damper().set_engagement(
            0, n < 2000 ? std::min(1.0, (n - 192) / 1200.0) : 0.4 + 0.1 * (b % 3));
      if (b == 400) (void)key->damper().lift_now(0);  // off the tick grid
      if (b % 2 == 0)
        key->process<false>(out, 16);
      else
        key->process<true>(out, 16);
    }
    g_watch = false;
    INFO("K " << K);
    CHECK(g_allocs.load() == 0);
    CHECK(key->damper().commits() > 100);
    if (K > 0) {
      CHECK(key->cluster().substep_group(0).runs() > 0);
      CHECK(key->cluster().substep_group(0).commits() > 100);
    }
  }
}

// ADR-0002 9.4 "Real time": zero allocations and the new law-evaluation bound held. 6.10: "The new
// worst case per host sample, in a cluster where a sub-stepped component runs passes, becomes P_max
// host solves, P_max K times 5.4's law-evaluation bound per sub-stepped contact and P_max times that
// bound per host-rate contact, plus the acceptance checks". Per host step and with 5.4's bound B(C)
// for C contacts (29 for one, 139 C + 448 for more; no rigid rows here), the test checks each part
// where it is spent: a group's fast cluster at most runs K B(C_g), with at most P_max runs; the
// host cluster at most solves (B(C_h) + sum of K_g C_g over the groups), its host-rate contacts'
// solves and the acceptance checks (K_g C_g laws per group judged at a solve), with at most P_max
// solves; so the step stays within P_max (B(C_h) + sum of K_g (B(C_g) + C_g)). Scenes: six
// sub-stepped and two host-rate keys on one segment (felt lambda 1 s/m), a random key thrown at
// 1-61 m/s, restruck in contact or suddenly released every 7 steps, at 48 and 96 kHz; and the ten
// top keys at the selection's K struck ff together every 24 ms. These reach the solve cap: in
// double, the audio path, 4748 of the 19 520 steps take P_max host solves (no Newton failure); in
// the float configuration 3385, and the clusters' Newton failures (fallbacks, 383), whose
// evaluations count in 5.4's bound.
TEST_CASE("T5 and ADR-0002 6.10: sub-stepped steps allocate nothing and keep the law-evaluation bound",
          "[rt][T5][substep]") {
  using T = bdsm::sample_t;
  constexpr int kMaxPasses = bdsm::SubstepGroup<T>::kMaxPasses;
  const auto b54 = [](int contacts) -> std::uint64_t {
    return contacts <= 0 ? 0U : (contacts == 1 ? 29U : 139U * static_cast<std::uint64_t>(contacts) + 448U);
  };
  struct Tally {
    long steps = 0;
    long breaches = 0;         // a part over its bound
    long at_cap = 0;           // steps with P_max host solves
    long full_runs = 0;        // group steps with P_max runs
    double worst_share = 0.0;  // the step's evaluations / 6.10's worst case
    std::uint64_t worst_step = 0;
  } t;
  const auto run_scene = [&](bdsm::KeyChord<T>& ch, int steps, const auto& events) {
    const bdsm::KeyChordSpec& cs = ch.spec();
    int host_contacts = 0;
    std::uint64_t worst_case = 0;  // P_max (B(C_h) + sum K_g (B(C_g) + C_g))
    for (int k = 0; k < cs.keys; ++k)
      if (cs.key[k].substeps == 0) host_contacts += cs.key[k].unison;
    worst_case = b54(host_contacts);
    for (int k = 0; k < cs.keys; ++k) {
      const int K = cs.key[k].substeps;
      if (K > 0)
        worst_case += static_cast<std::uint64_t>(K) *
                      (b54(cs.key[k].unison) + static_cast<std::uint64_t>(cs.key[k].unison));
    }
    worst_case *= kMaxPasses;
    std::uint64_t fast0[bdsm::KeyChordSpec::kMaxKeys] = {};
    float y = 0.0f;
    for (int n = 0; n < steps; ++n) {
      events(ch, n);
      const std::uint64_t host0 = ch.cluster().contact_law_evaluations();
      for (int k = 0; k < cs.keys; ++k)
        if (cs.key[k].substeps > 0) fast0[k] = ch.contact_cluster(k).contact_law_evaluations();
      ch.process(&y, 1);
      const int solves = ch.cluster().substep_last_solves();
      std::uint64_t judged = 0;  // the acceptance's laws per solve: K_g C_g per running group
      std::uint64_t total = ch.cluster().contact_law_evaluations() - host0;
      for (int k = 0; k < cs.keys; ++k) {
        const int K = cs.key[k].substeps;
        if (K == 0) continue;
        const bdsm::SubstepGroup<T>& g = ch.group(k);
        const std::uint64_t fast = ch.contact_cluster(k).contact_law_evaluations() - fast0[k];
        total += fast;
        t.breaches += fast > static_cast<std::uint64_t>(g.last_runs() * K) * b54(cs.key[k].unison) ? 1 : 0;
        t.breaches += g.last_runs() > kMaxPasses ? 1 : 0;
        t.full_runs += g.last_runs() == kMaxPasses ? 1 : 0;
        if (g.last_active()) judged += static_cast<std::uint64_t>(K * cs.key[k].unison);
      }
      const std::uint64_t host = ch.cluster().contact_law_evaluations() - host0;
      t.breaches += host > static_cast<std::uint64_t>(solves) * (b54(host_contacts) + judged) ? 1 : 0;
      t.breaches += solves > kMaxPasses ? 1 : 0;
      t.breaches += total > worst_case ? 1 : 0;
      t.at_cap += solves == kMaxPasses ? 1 : 0;
      t.worst_step = std::max(t.worst_step, total);
      t.worst_share = std::max(t.worst_share, static_cast<double>(total) / static_cast<double>(worst_case));
      ++t.steps;
    }
  };
  // The arenas and the keys are built before the watch; nothing inside it may allocate.
  std::unique_ptr<bdsm::HeapArena> arenas[3];
  std::unique_ptr<bdsm::KeyChord<T>> chords[3];
  for (int i = 0; i < 3; ++i) {
    bdsm::KeyChordSpec cs;
    cs.fs = i == 1 ? 96000.0 : 48000.0;
    if (i < 2) {
      const int notes[8] = {108, 107, 105, 102, 100, 97, 93, 91};
      const int ks[8] = {3, 5, 4, 2, 8, 2, 0, 0};
      cs.keys = 8;
      for (int k = 0; k < 8; ++k) {
        cs.key[k] = bdsm::default_piano_key(notes[k], cs.fs);
        cs.key[k].substeps = ks[k];
        cs.key[k].added_partial = false;  // so that there are passes: the worst case is theirs
        cs.key[k].hammer.felt_lambda_s_m = 1.0;
        cs.segment[k] = 14;
      }
    } else {
      cs.keys = 10;
      for (int k = 0; k < 10; ++k) {
        cs.key[k] = bdsm::default_piano_key(108 - k, cs.fs);
        const int K = bdsm::substep_count(108 - k, cs.fs);
        cs.key[k].substeps = K >= 2 ? K : 0;
      }
    }
    arenas[i] = std::make_unique<bdsm::HeapArena>(bdsm::KeyChord<T>::required_bytes(cs));
    chords[i] = std::make_unique<bdsm::KeyChord<T>>();
    REQUIRE(chords[i]->init(*arenas[i], cs) == bdsm::Status::ok);
  }
  std::uint32_t lcg = 3;  // a portable generator: no allocation, the same draws everywhere
  const auto u = [&lcg]() {
    lcg = lcg * 1664525U + 1013904223U;
    return static_cast<double>(lcg >> 8) * 0x1.0p-24;
  };
  const auto restrikes = [&u](bdsm::KeyChord<T>& ch, int n) {
    if (n % 7 != 0) return;
    const int k = static_cast<int>(u() * 8.0) % 8;
    if (u() < 0.5) {
      (void)ch.strike(k, 1.0 + 60.0 * u());
    } else {
      for (int i = 0; i < ch.spec().key[k].unison; ++i)
        ch.contact_cluster(k).set_contact_compression(ch.contact_id(k, i), (u() - 0.7) * 2e-4);
    }
  };
  const auto top_chord = [](bdsm::KeyChord<T>& ch, int n) {
    if (n % 1152 == 0)
      for (int k = 0; k < ch.spec().keys; ++k) (void)ch.strike_velocity(k, 127.0);
  };
  g_allocs = 0;
  g_watch = true;
  run_scene(*chords[0], 4000, restrikes);
  run_scene(*chords[1], 4000, restrikes);
  run_scene(*chords[2], 10 * 1152, top_chord);
  g_watch = false;
  INFO(t.steps << " steps, " << t.at_cap << " with P_max host solves, " << t.full_runs
               << " group steps with P_max runs; most law evaluations in a step " << t.worst_step << ", "
               << t.worst_share << " of 6.10's worst case; " << t.breaches << " parts over their bound");
  CHECK(g_allocs.load() == 0);
  CHECK(t.breaches == 0);
  CHECK(t.at_cap > 0);
  CHECK(t.full_runs > 0);
}

// The control layer on the audio thread's path (M3 I2): process() with every MIDI kind the
// decoder handles, the pre-roll queue and its overflow flush, control ticks, the Tier-B
// setters and reset(). Under the rtsan preset these are [[clang::nonblocking]] functions that
// RealtimeSanitizer checks. Building the layers, the recorder and the event stream
// allocates and is not watched.
TEST_CASE("T5 no allocation in the control layer: events, ticks, pre-roll, setters", "[rt][T5][control]") {
  constexpr int kBlock = 128;
  constexpr std::int64_t kTotal = 48000;
  bdsm::ControlSpec spec = bdsm::piano_control_spec();
  spec.pre_roll_samples = 32;
  auto layer = std::make_unique<bdsm::ControlLayer>();
  REQUIRE(layer->configure(spec, 48000.0) == bdsm::Status::ok);
  bdsm::ControlSpec flood_spec = bdsm::piano_control_spec();
  flood_spec.pre_roll_samples = bdsm::ControlSpec::kMaxPreRollSamples;
  auto flood = std::make_unique<bdsm::ControlLayer>();
  REQUIRE(flood->configure(flood_spec, 48000.0) == bdsm::Status::ok);
  bdsmtest::Recorder rec(1 << 14);
  bdsmtest::Recorder flood_rec(1 << 12);

  // Pre-split the stream into blocks.
  const std::vector<bdsmtest::TimedEvent> stream = bdsmtest::random_stream(5, kTotal);
  std::vector<std::vector<bdsm::TimedMidi>> blocks(static_cast<std::size_t>(kTotal / kBlock));
  for (const bdsmtest::TimedEvent& e : stream) {
    bdsm::TimedMidi m = e.msg;
    m.offset = static_cast<std::int32_t>(e.time % kBlock);
    blocks[static_cast<std::size_t>(e.time / kBlock)].push_back(m);
  }
  std::vector<bdsm::TimedMidi> notes(300);  // overflows the 256-event pre-roll queue
  for (int i = 0; i < 300; ++i) {
    notes[i].offset = i;
    notes[i].size = 3;
    notes[i].bytes[0] = 0x90;
    notes[i].bytes[1] = static_cast<std::uint8_t>(21 + i % 88);
    notes[i].bytes[2] = 100;
  }
  bdsm::ControlParams params = layer->params();
  params.touch.gamma = 1.5;
  params.sostenuto_mode = bdsm::SostenutoMode::keys_down;

  g_allocs = 0;
  g_watch = true;
  for (std::size_t b = 0; b < blocks.size(); ++b) {
    if (b == blocks.size() / 2) {
      (void)layer->set_params(params);
      (void)layer->set_pedal_curve(0, bdsm::LiftCurve{0.4, 0.2}, 0.005);
    }
    rec.block_start = layer->now();
    layer->process(blocks[b].data(), static_cast<int>(blocks[b].size()), kBlock, rec);
  }
  layer->reset();
  rec.block_start = 0;
  rec.rendered_to = 0;
  layer->process(blocks[0].data(), static_cast<int>(blocks[0].size()), kBlock, rec);
  flood->process(notes.data(), static_cast<int>(notes.size()), 512, flood_rec);
  flood->process(nullptr, 0, bdsm::ControlSpec::kMaxPreRollSamples, flood_rec);
  g_watch = false;

  CHECK(g_allocs.load() == 0);
  CHECK_FALSE(rec.overflow);
  CHECK_FALSE(rec.render_gap);
  CHECK(rec.n_throws > 100);
  CHECK(rec.n_releases > 100);
  CHECK(rec.n_frames == kTotal / bdsm::kControlPeriod + kBlock / bdsm::kControlPeriod);
  CHECK(flood->overflow_count() == 1);
  CHECK(flood_rec.n_throws == 300);
}

TEST_CASE("T5 no allocation in board_standin_generate (a control-rate regeneration)", "[rt][T5][board]") {
  bdsm::BoardStandinSpec spec = bdsm::default_board_standin();
  bdsm::HeapArena arena(bdsm::board_standin_bytes(spec));
  bdsm::BoardStandin d;
  REQUIRE(bdsm::board_standin_alloc(spec, arena, d) == bdsm::Status::ok);
  g_allocs = 0;
  g_watch = true;
  const bdsm::Status first = bdsm::board_standin_generate(spec, d);
  spec.plate.loss_factor = 0.03;  // a morph step: same modes, new decays
  spec.bridges.rocking_scale = 0.8;
  const bdsm::Status second = bdsm::board_standin_generate(spec, d);
  g_watch = false;
  CHECK(first == bdsm::Status::ok);
  CHECK(second == bdsm::Status::ok);
  CHECK(g_allocs.load() == 0);
}

TEST_CASE("T5 no allocation in the case noise: events, impacts, joint solves, sleep, audit",
          "[rt][T5][case]") {
  const bdsm::CaseNoiseSpec spec;
  bdsm::HeapArena arena(bdsm::CaseNoise<bdsm::sample_t>::required_bytes(spec));
  auto cn = std::make_unique<bdsm::CaseNoise<bdsm::sample_t>>();
  REQUIRE(cn->init(arena, spec) == bdsm::Status::ok);
  constexpr int kBlock = 64;
  std::vector<float> m0(kBlock), m1(kBlock), force(kBlock);
  std::vector<double> energy(kBlock), balance(kBlock);
  float* mics[2] = {m0.data(), m1.data()};
  bdsm::CaseTelemetry tel;
  tel.force = force.data();
  tel.energy = energy.data();
  tel.balance_error = balance.data();
  const int blocks = static_cast<int>(4.0 * spec.fs) / kBlock;  // long enough to sleep
  g_allocs = 0;
  g_watch = true;
  for (int i = 0; i < 10; ++i) cn->key_bottom(48 + 3 * i, 1.0, 3);  // a chord: the joint solve
  cn->pedal_impact(2, true, 0.3, 10);
  for (int b = 0; b < blocks; ++b) {
    if (b == 2)
      for (int i = 0; i < 10; ++i) cn->hammer_return(48 + 3 * i, 0.009, 2.5, i);
    if (b == 3) cn->pedal_impact(2, false, 0.3, 200);  // offset past the block
    if ((b & 1) != 0)
      cn->process<true>(mics, kBlock, &tel);
    else
      cn->process(mics, kBlock);
  }
  const bool slept = cn->idle();
  for (int i = 0; i < 40; ++i) cn->key_bottom(30 + i, 0.5, i);  // more than the 24 slots: steals
  cn->process<true>(mics, kBlock, &tel);
  cn->reset();
  cn->key_bottom(60, 0.4, 5);
  cn->process(mics, 0);  // an empty block: the event moves to the next block's start
  cn->process(mics, kBlock);
  g_watch = false;
  CHECK(g_allocs.load() == 0);
  CHECK(slept);
  CHECK(cn->solver_failures() == 0);
  CHECK(cn->joint_solves() > 0);
  CHECK(cn->steals() > 0);
}

// The high-band FDN (ADR-0002 I6) and its drive high-pass on the audio path: blocks with and
// without a drive and outputs, audited blocks, single steps, the energy readout and clear().
// configure() is a design step, not audio-path code, but allocates nothing either.
TEST_CASE("T5 no allocation in the high-band FDN and its drive high-pass", "[rt][T5][fdn]") {
  const double fs = 48000.0;
  for (const int lines : {16, 32}) {
    bdsm::FdnTailParams p;
    p.lines = lines;
    p.length_spread = lines == 32 ? 0.5 : 0.3;  // 32 primes near n fs / 32 need the wider spread
    const int cap = bdsm::FdnTail<bdsm::sample_t>::capacity_for(p.board.modal_density_per_hz, fs);
    bdsm::HeapArena arena(bdsm::FdnTail<bdsm::sample_t>::required_bytes(cap) +
                          bdsm::HighBandDrive<bdsm::sample_t>::required_bytes(lines));
    auto fdn = std::make_unique<bdsm::FdnTail<bdsm::sample_t>>();
    REQUIRE(fdn->init(arena, cap, fs) == bdsm::Status::ok);
    bdsm::HighBandDrive<bdsm::sample_t> hp;  // the bridge's high-pass, the one on the path
    constexpr int kBlock = 128;
    std::vector<bdsm::sample_t> drive(static_cast<std::size_t>(kBlock) * lines), out0(kBlock), out1(kBlock);

    g_allocs = 0;
    g_watch = true;
    const bdsm::Status configured = fdn->configure(p);
    const bdsm::Status hp_configured = hp.init(arena, lines, p.board.modal_cutoff_hz, fs);
    g_watch = false;
    CHECK(g_allocs.load() == 0);
    REQUIRE(configured == bdsm::Status::ok);
    REQUIRE(hp_configured == bdsm::Status::ok);
    CHECK(fdn->lines() == lines);

    g_allocs = 0;
    g_watch = true;
    bdsm::FdnAudit audit;
    double energy = 0.0;
    for (int b = 0; b < 200; ++b) {
      for (int n = 0; n < kBlock; ++n) {
        double u[bdsm::fdn::kMaxLines];
        for (int i = 0; i < lines; ++i) u[i] = 1e-3 * std::sin(0.37 * (b * kBlock + n) + 1.3 * i);
        bdsm::FrameDriveSink<bdsm::sample_t> sink{drive.data() + static_cast<std::ptrdiff_t>(n) * lines,
                                                  lines};
        hp.push(std::span<const double>(u, static_cast<std::size_t>(lines)), sink);
      }
      if (b % 4 == 0)
        fdn->process_audited(drive.data(), out0.data(), out1.data(), kBlock, audit);
      else if (b % 4 == 1)
        fdn->process(nullptr, out0.data(), nullptr, kBlock);
      else
        fdn->process(drive.data(), out0.data(), out1.data(), kBlock);
      bdsm::sample_t m[2];
      fdn->step(drive.data(), m);
      if (b % 50 == 0) energy += fdn->energy();
    }
    fdn->clear();
    hp.reset();
    g_watch = false;
    CHECK(g_allocs.load() == 0);
    CHECK(audit.input > 0.0);
    CHECK(energy > 0.0);
  }
}

TEST_CASE("T5 no allocation in the wired two-axis key: stand-in, 32 elements, FDN, mics, audit",
          "[rt][T5][wire]") {
  const double fs = 48000.0;
  bdsm::BridgeKeySpec spec = bdsm::default_bridge_key(60, fs);
  bdsm::HeapArena arena(bdsm::BridgeKey<bdsm::sample_t>::required_bytes(spec) +
                        bdsm::FdnDriveBuffer::required_bytes(32, 64));
  auto key = std::make_unique<bdsm::BridgeKey<bdsm::sample_t>>();
  REQUIRE(key->init(arena, spec) == bdsm::Status::ok);
  REQUIRE(key->tail().ready());
  bdsm::FdnDriveBuffer buf;
  REQUIRE(buf.init(arena, 32, 64) == bdsm::Status::ok);
  constexpr int kBlock = 64;
  std::vector<float> l(kBlock), r(kBlock), rad0(kBlock), fdn1(kBlock), vol(kBlock);
  std::vector<double> bal(kBlock), energy(kBlock);
  bdsm::BridgeKeyTelemetry tel;
  tel.drive = &buf;
  tel.radiation[0] = rad0.data();
  tel.fdn[1] = fdn1.data();
  tel.volume = vol.data();
  tel.balance_error = bal.data();
  tel.fdn_energy = energy.data();

  g_allocs = 0;
  g_watch = true;
  bool struck = key->strike_velocity(100.0);
  for (int b = 0; b < 40; ++b) {
    buf.rewind();
    if (b % 3 == 0)
      key->process<true>(l.data(), r.data(), kBlock, &tel);
    else
      key->process(l.data(), r.data(), kBlock, b % 2 == 0 ? &tel : nullptr);
    if (b == 20) struck = struck && key->strike_velocity(60.0);
  }
  key->process(l.data(), kBlock);
  g_watch = false;
  CHECK(g_allocs.load() == 0);
  CHECK(struck);
  CHECK(key->fdn_energy() > 0.0);
}

namespace {

/// The default piano with four keys, two of them sub-stepped, which run every line that 88 do.
std::unique_ptr<bdsm::PianoSpec> four_keys() {
  auto spec = std::make_unique<bdsm::PianoSpec>(bdsm::default_piano_spec(48000.0));
  for (int k = 0; k < bdsm::PianoSpec::kKeys; ++k) {
    const int note = bdsm::PianoSpec::kLowestNote + k;
    spec->keys[k].present = note == 36 || note == 60 || note == 64 || note == 100;
  }
  spec->pickups = true;
  return spec;
}

/// Plays a four-key piano under the watch, over everything that takes a path of its own: throws and
/// restrikes at the host rate and sub-stepped, una corda, catches into the case, dampers falling and lifted,
/// all three pedals, all sound off, notes off the keyboard, silent holds, clear and reset, falling asleep, a
/// sleep and a wake, with and without the audit and every telemetry array.
void plays_without_allocating(bdsm::Piano<bdsm::sample_t>* piano) {
  constexpr int kBlock = 480;
  std::vector<float> l(kBlock), r(kBlock);
  std::vector<std::vector<double>> columns(13, std::vector<double>(kBlock));
  bdsm::PianoTelemetry tel;
  tel.energy = columns[0].data();
  tel.balance_error = columns[1].data();
  for (int j = 0; j < 2; ++j) {
    tel.board[j] = columns[static_cast<std::size_t>(2 + j)].data();
    tel.fdn[j] = columns[static_cast<std::size_t>(4 + j)].data();
    tel.case_noise[j] = columns[static_cast<std::size_t>(6 + j)].data();
  }
  tel.note = 60;
  tel.force = columns[8].data();
  tel.compression = columns[9].data();
  tel.hammer_velocity = columns[10].data();
  tel.key_energy = columns[11].data();
  tel.pickup = columns[12].data();
  // One script per block: {offset, status, data 1, data 2}.
  const std::vector<std::vector<std::array<int, 4>>> script = {
      {{0, 0xB0, 64, 127}, {10, 0x90, 36, 100}, {10, 0x90, 60, 110}, {11, 0x90, 100, 127}},
      {{0, 0x80, 60, 64}, {100, 0x90, 60, 90}, {200, 0xB0, 66, 127}, {300, 0x90, 12, 90}},
      {{5, 0xB0, 67, 127}, {40, 0x90, 64, 120}, {400, 0xB0, 64, 0}},
      {{0, 0xB0, 66, 0}, {1, 0x80, 36, 10}, {2, 0x80, 60, 64}, {3, 0x80, 64, 127}, {479, 0x80, 100, 64}},
      {},
      {{7, 0x90, 60, 127}, {200, 0xB0, 120, 0}},
      {{0, 0x90, 64, 80}},
  };
  std::vector<std::vector<bdsm::TimedMidi>> events(script.size());
  for (std::size_t b = 0; b < script.size(); ++b)
    for (const std::array<int, 4>& e : script[b]) {
      bdsm::TimedMidi m;
      m.offset = e[0];
      m.size = 3;
      for (std::size_t i = 0; i < 3; ++i) m.bytes[i] = static_cast<std::uint8_t>(e[i + 1]);
      events[b].push_back(m);
    }

  g_allocs = 0;
  g_watch = true;
  bool held = piano->hold_silently(36, true);
  for (int pass = 0; pass < 2; ++pass) {
    for (std::size_t b = 0; b < events.size(); ++b) {
      const auto count = static_cast<int>(events[b].size());
      if ((b + static_cast<std::size_t>(pass)) % 2 == 0)
        piano->process<true>(events[b].data(), count, l.data(), r.data(), kBlock, &tel);
      else
        piano->process<false>(events[b].data(), count, l.data(), r.data(), kBlock, nullptr);
    }
    held = piano->hold_silently(36, false) && held;
    piano->clear();
    if (pass == 0) piano->reset();
  }
  // At rest since that clear: 0.12 s for two looks, and it sleeps; the pedal under it; the note that wakes
  // it.
  for (int b = 0; b < 12; ++b) piano->process<false>(nullptr, 0, l.data(), r.data(), kBlock);
  const bool slept = piano->asleep();
  piano->process<true>(events[0].data(), 1, l.data(), r.data(), kBlock, &tel);
  const bool slept_on = piano->asleep();
  piano->process<false>(events[6].data(), 1, l.data(), r.data(), kBlock);
  g_watch = false;
  CHECK(g_allocs.load() == 0);
  CHECK(slept);
  CHECK(slept_on);
  CHECK_FALSE(piano->asleep());
  CHECK(held);
  CHECK(piano->books().thrown > 0.0);
  CHECK(piano->books().caught > 0.0);
  CHECK(piano->solver_failures() == 0);
}

}  // namespace

TEST_CASE("T5 no allocation in the piano: MIDI, throws, catches, dampers, pedals, audit, clear, reset, sleep",
          "[rt][T5][piano]") {
  const auto spec = four_keys();
  spec->blocks = false;  // sample by sample; the next case is the piano as it comes
  bdsm::HeapArena arena(bdsm::Piano<bdsm::sample_t>::required_bytes(*spec));
  auto piano = std::make_unique<bdsm::Piano<bdsm::sample_t>>();
  REQUIRE(piano->init(arena, *spec) == bdsm::Status::ok);
  plays_without_allocating(piano.get());
}

// The same playing with the strings in blocks: into them, out of them with hammers in flight and without, and
// all that the piano tells of itself meanwhile.
TEST_CASE("T5 no allocation in the piano with its strings in blocks", "[rt][T5][piano][blocks]") {
  const auto spec = four_keys();
  bdsm::HeapArena arena(bdsm::Piano<bdsm::sample_t>::required_bytes(*spec));
  auto piano = std::make_unique<bdsm::Piano<bdsm::sample_t>>();
  REQUIRE(piano->init(arena, *spec) == bdsm::Status::ok);
  REQUIRE(piano->blocks_ready());
  plays_without_allocating(piano.get());
  // A note, its hammer caught, and then calm: buffers that end inside a block, a pedal that moves every
  // damper, an audit, the queries that have to look inside a block, and the way out of the middle of one.
  // Then blows: the hammers handed back while they fly, taken in again, one of them thrown again.
  std::vector<float> l(480), r(480);
  bdsm::TimedMidi pedal;
  pedal.size = 3;
  pedal.bytes[0] = 0xB0, pedal.bytes[1] = 64;
  g_allocs = 0;
  g_watch = true;
  for (int b = 0; b < 10; ++b) piano->process<false>(nullptr, 0, l.data(), r.data(), 480);
  const bool inside = piano->in_blocks();
  for (int b = 0; b < 40; ++b) {
    pedal.bytes[2] = static_cast<std::uint8_t>(b < 20 ? 6 * b : 6 * (39 - b));
    piano->process<false>(&pedal, 1, l.data(), r.data(), 37);
  }
  piano->process<true>(nullptr, 0, l.data(), r.data(), 45);
  const double energy = piano->energy() + piano->key_energy(piano->key_of(64));
  piano->process<false>(nullptr, 0, l.data(), r.data(), 480);
  piano->leave_blocks();
  const bool outside = !piano->in_blocks();
  bdsm::TimedMidi blow;
  blow.size = 3;
  blow.bytes[0] = 0x90, blow.bytes[1] = 64, blow.bytes[2] = 100;
  piano->process<false>(nullptr, 0, l.data(), r.data(), 64);
  for (int b = 0; b < 3; ++b) {
    blow.offset = 3 + 7 * b;
    piano->process<false>(&blow, 1, l.data(), r.data(), 45);
    if (b == 1) piano->leave_blocks();
    piano->process<true>(nullptr, 0, l.data(), r.data(), 45);
  }
  const bool again = piano->in_blocks();
  g_watch = false;
  CHECK(g_allocs.load() == 0);
  CHECK(inside);
  CHECK(energy > 0.0);
  CHECK(outside);
  CHECK(again);
}

// The same playing on a full board, where the bridge has a place for each string: other sizes, the same
// lines.
TEST_CASE("T5 no allocation in the piano on a full board", "[rt][T5][piano][full_board]") {
  const auto spec = four_keys();
  spec->high_band = spec->fdn = false;  // the board has those modes itself
  const std::vector<std::byte> file = bdsmtest::some_piano_board(40).table().file();
  bdsm::ModeTable table;
  REQUIRE(table.open(file) == bdsm::Status::ok);
  bdsm::HeapArena board_arena(bdsm::FullBoard::required_bytes(table, spec->fs));
  bdsm::FullBoard board;
  REQUIRE(board.init(board_arena, table, spec->fs) == bdsm::Status::ok);
  bdsm::HeapArena strings_arena(bdsm::PianoStringTable::required_bytes(*spec));
  auto strings = std::make_unique<bdsm::PianoStringTable>();
  REQUIRE(bdsm::make_piano_strings(*spec, strings_arena, *strings) == bdsm::Status::ok);
  bdsm::HeapArena arena(bdsm::Piano<bdsm::sample_t>::required_bytes(*spec, *strings, board));
  auto piano = std::make_unique<bdsm::Piano<bdsm::sample_t>>();
  REQUIRE(piano->init(arena, *spec, *strings, board) == bdsm::Status::ok);
  plays_without_allocating(piano.get());
}

TEST_CASE("T5 the allocation hook itself detects allocations", "[rt][T5]") {
  static void* volatile sink = nullptr;  // a direct operator new call cannot be elided
  static void* volatile aligned_sink = nullptr;
  constexpr std::align_val_t kAlign{256};
  g_allocs = 0;
  g_watch = true;
  sink = ::operator new(64);
  aligned_sink = ::operator new(100, kAlign);  // the path HeapArena takes
  g_watch = false;
  CHECK(reinterpret_cast<std::uintptr_t>(aligned_sink) % 256 == 0);
  ::operator delete(sink);
  ::operator delete(aligned_sink, kAlign);
  CHECK(g_allocs.load() == 2);
}

// The engine facade on the plugin's audio path: parameter changes by index and by ID at
// offsets, MIDI with offsets (in and out of order, past the block end, malformed, overflowing
// the queue), the sidechain in place, on one channel and absent, a null output, empty blocks
// and blocks longer than max_block, reset. Under the rtsan preset every BDSM_NONBLOCKING facade
// and stub function also runs under RealtimeSanitizer.
TEST_CASE("T5 no allocation in the engine facade: set_param, push_midi, process, reset", "[rt][T5]") {
  namespace pp = bdsm::engine::piano::param;
  auto eng = std::make_unique<bdsm::engine::StubPiano>();
  REQUIRE(eng->prepare(48000.0, 256) == bdsm::Status::ok);
  constexpr int kBlock = 256;
  std::array<float, 4 * kBlock> l{};
  std::array<float, 4 * kBlock> r{};
  const std::uint8_t on[3] = {0x90, 60, 100};
  const std::uint8_t off[3] = {0x80, 60, 0};
  const std::uint8_t pedal[3] = {0xB0, 64, 127};
  const std::uint8_t sysex[3] = {0xF0, 1, 0xF7};
  float peak = 0.0f;
  g_allocs = 0;
  g_watch = true;
  for (int b = 0; b < 400; ++b) {
    const int n = b % 7 == 3 ? 0 : (b % 11 == 5 ? 4 * kBlock : kBlock);
    (void)eng->set_param(pp::output_gain_db, static_cast<float>(-(b % 12)));
    (void)eng->set_param(pp::sidechain_monitor, static_cast<float>(b % 2), b % kBlock);
    (void)eng->set_param("touch_gamma", 2.0f, 17);
    (void)eng->set_param("no_such_param", 1.0f, 0);
    (void)eng->push_midi(off, 3, 200);
    (void)eng->push_midi(on, 3, b % kBlock);
    (void)eng->push_midi(pedal, 3, 5000);
    (void)eng->push_midi(sysex, 3, 0);
    if (b % 50 == 0) {
      for (int i = 0; i < bdsm::engine::Engine::kMaxEventsPerBlock + 1; ++i)
        (void)eng->push_midi(on, 3, i % kBlock);
    }
    for (int i = 0; i < n; ++i) l[static_cast<std::size_t>(i)] = r[static_cast<std::size_t>(i)] = 0.01f;
    switch (b % 4) {
      case 0:
        eng->process(l.data(), r.data(), l.data(), r.data(), n);  // sidechain in place
        break;
      case 1:
        eng->process(l.data(), nullptr, l.data(), r.data(), n);  // one sidechain channel
        break;
      case 2:
        eng->process(l.data(), r.data(), n);  // no sidechain
        break;
      default:
        eng->process(l.data(), r.data(), nullptr, r.data(), n);  // a null output
        break;
    }
    for (int i = 0; i < n; ++i) peak = std::max(peak, std::fabs(r[static_cast<std::size_t>(i)]));
    if (b % 100 == 99) eng->reset();
  }
  g_watch = false;
  CHECK(g_allocs.load() == 0);
  CHECK(peak > 0.01f);               // notes and sidechain both reached the output
  CHECK(eng->dropped_events() > 0);  // the overflow path ran
}

// The output stage: the facade's safety limiter with the stub driven far over 0 dBFS, and the
// limiter alone on blocks with overs, inf and NaN. Under the rtsan preset both also run under
// RealtimeSanitizer.
TEST_CASE("T5 no allocation in the safety limiter and the facade's output stage", "[rt][T5][I8]") {
  namespace pp = bdsm::engine::piano::param;
  auto eng = std::make_unique<bdsm::engine::StubPiano>();
  REQUIRE(eng->prepare(48000.0, 128) == bdsm::Status::ok);
  (void)eng->set_param(pp::output_gain_db, 12.0f);
  for (int key = 40; key < 70; ++key) {
    const std::uint8_t on[3] = {0x90, static_cast<std::uint8_t>(key), 127};
    (void)eng->push_midi(on, 3, key % 128);
  }
  bdsm::output::SafetyLimiter lim;
  constexpr int kBlock = 128;
  std::array<float, kBlock> l{};
  std::array<float, kBlock> r{};
  std::array<float, kBlock> x{};
  const float inf = std::numeric_limits<float>::infinity();
  const float nan = std::numeric_limits<float>::quiet_NaN();
  g_allocs = 0;
  g_watch = true;
  for (int b = 0; b < 300; ++b) {
    eng->process(l.data(), r.data(), kBlock);
    for (int i = 0; i < kBlock; ++i) x[static_cast<std::size_t>(i)] = 0.05f * static_cast<float>(i - 64);
    x[3] = inf;
    x[4] = -inf;
    x[5] = nan;
    lim.process(x.data(), kBlock);
    (void)lim.limit(2.0f);
  }
  g_watch = false;
  CHECK(g_allocs.load() == 0);
  CHECK(eng->limiter().stats().over_knee > 0);  // the facade's limiter was engaged
  CHECK(lim.stats().nonfinite == 900);
}
