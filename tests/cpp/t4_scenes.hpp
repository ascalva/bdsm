#pragma once
// -- Tests / T4's random scenes -----------------------------------------------------------------------------
// OBJECT:    build_scene(), which draws a random cluster from a seed: banks, strings, rigid and spring-damper
//            junctions, contacts and impulses, and, asked for, sub-stepped piano keys on bridges with their
//            strikes, dampers and known efforts; and the types of what it draws (Scene, FuzzKey, KeyEvent).
// INVARIANT: a seed, a rate, a duration and with_keys give one scene, the same draws in the same order
//            whatever the job path is asked for (JobAsks draws from a stream of its own), so a scene built
//            twice, once to step serially and once for jobs, is the same scene; the draws depend on the
//            standard library (its distributions differ between libc++ and libstdc++).
// ENFORCED:  test: test_fuzz.cpp (T4: energy, balance and passivity on every scene drawn), t21/
//            test_t21_random.cpp (the job path gives step()'s bits on them); review: the draws' order.
// SEE:       test_fuzz.cpp (T4, its scenes described at length), t21/random_scene.hpp (a scene of these as a
//            T21 scene), ADR-0001 section 7, ADR-0002 9.4.
//
// What a scene is made of, in the order it is drawn:
//
//   part               how many    what is drawn
//   banks              1-4         1-24 modes or a rigid body, 1-16 ports (8% have 17-32), half of them with
//                                  1-4 one-port elements (ADR-0002 5.3)
//   strings            0-3         Craig-Bampton strings of 4-48 modes on a random bank's port, one in five
//                                  on none
//   keys (asked for)   1-3         a sub-stepped piano key each (its fast cluster and group, K = 1-8), on a
//                                  bridge of its own or the last key's
//   junctions          0-4         rigid or spring-damper rows on one or two random ports
//   contacts           0-3         Hunt-Crossley contacts between two random ports, some closed at the start
//   bridges' junctions 0-2 each    each bridge joined to the random banks
//   impulses           1 or more   known efforts at random steps, about ten a second; the first at step 0
//   keys' events                   strikes, restrikes, dampers lifted and lowered, known efforts
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <memory>
#include <random>
#include <span>
#include <vector>

#include "bdsm/assemblies/dampers.hpp"
#include "bdsm/assemblies/piano_tables.hpp"
#include "bdsm/assemblies/string_key.hpp"
#include "bdsm/config.hpp"
#include "bdsm/junctions/cluster.hpp"
#include "bdsm/resonators/mode_design.hpp"
#include "bdsm/resonators/string_modes.hpp"
#include "bdsm/rt/arena.hpp"

#include "test_util.hpp"

namespace bdsmtest::t4 {

// ===========================================================================================================
// A scene's parts
// ===========================================================================================================

/// One piano key of a T4 scene with sub-stepped keys: StringKey's sub-stepped parts (its init(),
/// without the board: the strings sit on the scene's host ports) built from the Cluster API.
template <class T>
struct FuzzKey {
  bdsm::StringKeySpec spec;                 ///< the key's: its hammer, strings and damper
  int K = 1;                                ///< sub-steps per host step
  int unison = 1;                           ///< strings struck, each in two polarizations
  bool damped = false;                      ///< it has the table's damper
  std::unique_ptr<bdsm::HeapArena> arena;   ///< what the parts below are carved from
  bdsm::ModalBank<T> hammer;                ///< the fast cluster's bank 0: a rigid body
  bdsm::CBString<T> str[6];                 ///< the strings, vertical and horizontal in turn
  bdsm::Cluster<T> fast;                    ///< the fast cluster
  bdsm::SubstepGroup<T> group;              ///< its group, the host's (index: the key's)
  int con[3] = {-1, -1, -1};                ///< the felt contact of each unison string
  int outer[6] = {-1, -1, -1, -1, -1, -1};  ///< the host's string index of each fast string
  int host_bank[6] = {};                    ///< ... its host bank there,
  int host_port[6] = {};                    ///< ... the port on it,
  double weight[6] = {};                    ///< ... and the weight
  double c_full[6] = {};                    ///< each string's dashpot at full engagement [N s/m]
  int damper = -1;                          ///< the scene driver's damper (-1: none)
  int bridge = -1;                          ///< its bridge (Scene::bridges)
  /// The key's strings: two polarizations of each of the unison's.
  [[nodiscard]] int strings() const { return 2 * unison; }
};

/// A key's event at a host step (before the step): a strike, a lift (lift_now) or an engagement
/// (set_engagement, staged for the next control tick), or a known effort.
struct KeyEvent {
  /// What it does.
  enum Kind {
    strike,              ///< the hammer thrown (strike_key)
    lift,                ///< its damper lifted at once (DamperDriver::lift_now)
    engage,              ///< its damper's engagement, from the next control tick on
    fast_string_effort,  ///< a known effort on a fast string's port, for the step
    hammer_effort,       ///< ... on the hammer
    host_string_effort,  ///< ... on the host's row of a fast string
  };
  int step = 0;        ///< the host step it comes before
  int key = 0;         ///< the key
  Kind kind = strike;  ///< what it does
  double value = 0.0;  ///< the speed [m/s], the engagement (0 .. 1) or the effort [N]
  int string = 0;      ///< a fast string (its index in the key)
  int port = 0;        ///< its interior port
  double off[3] = {};  ///< a strike's extra gap per contact, in host samples of travel
};

/// A random scene: T4's hosts, its impulses, and the sub-stepped keys with their events. What one
/// build_scene() call draws from one seed; the parts of the cluster outlive it (declared before it).
template <class T>
struct Scene {
  std::vector<std::unique_ptr<bdsmtest::OwnedBank<T>>> banks;      ///< the random banks
  std::vector<std::unique_ptr<bdsmtest::OwnedString<T>>> strings;  ///< the host-rate strings
  std::unique_ptr<bdsmtest::OwnedCluster<T>> oc;                   ///< the host cluster
  /// One impulse: a known effort for one step.
  struct Input {
    int step;        ///< the step
    bool to_string;  ///< on a string's interior port, else on a bank's
    int owner;       ///< the string, or the bank
    int port;        ///< its port
    double effort;   ///< [N]
  };
  std::vector<Input> inputs;  ///< the impulses, as drawn (not in step order)
  // Sub-stepped keys (none in T4's plain scenes), their bridges and the driver of their dampers.
  std::vector<std::unique_ptr<FuzzKey<T>>> keys;                 ///< the keys
  std::vector<std::unique_ptr<bdsmtest::OwnedBank<T>>> bridges;  ///< the driving points they sit on
  std::unique_ptr<bdsm::HeapArena> driver_arena;                 ///< the damper driver's memory
  std::unique_ptr<bdsm::DamperDriver<T>> driver;                 ///< the damped keys' dampers (null: none)
  std::vector<KeyEvent> key_events;                              ///< the keys' events, in step order
};

/// What a scene's cluster is built with for its jobs (Cluster::bind_executor): how many participants may
/// run them, and whether its plan is cut up. A default one builds T4's serial scenes.
struct JobAsks {
  int participants = 1;  ///< Capacity::max_participants
  /// Asks for the plan's optional forms, drawn from a stream of their own: three in four of the banks and
  /// bridges split into up to 4 mode and 4 port ranges, a third of the host-rate strings units of their own,
  /// a third split into up to 4 mode and 3 port ranges. They change no bit of step().
  bool forms = false;
};

// ===========================================================================================================
// Drawing a scene
// ===========================================================================================================

/// A draw from lo to hi, uniform in its logarithm.
inline double log_uniform(std::mt19937_64& rng, double lo, double hi) {
  std::uniform_real_distribution<double> u(std::log(lo), std::log(hi));
  return std::exp(u(rng));
}

inline constexpr int kMaxFuzzBanks = 4;      ///< random banks per scene at most (at least one)
inline constexpr int kMaxFuzzPorts = 32;     ///< ModalBank::kMaxPorts: the generic kernels (P > 4) run too
inline constexpr int kCommonFuzzPorts = 16;  ///< most banks draw 1-16 ports; about 8% draw 17-32
inline constexpr int kMaxFuzzElements = 4;   ///< one-port elements per bank (half the banks have some)
inline constexpr int kMaxFuzzStrings = 3;    ///< host-rate strings per scene at most
inline constexpr int kMaxFuzzContacts = 3;   ///< host contacts per scene at most
inline constexpr int kMaxFuzzKeys = 3;       ///< sub-stepped keys per scene (T4 with sub-stepped keys)

/// A key's fast side, as StringKey::init builds a sub-stepped key's (the hammer, the polarized
/// strings with the strike, pickup and, damped, felt ports, the fast cluster with the felt contacts
/// and the group), at K sub-steps of the host rate fs. False if a part refuses.
template <class T>
bool build_key(FuzzKey<T>& k, int note, int K, int unison, bool damped, double lambda, double fs) {
  k.spec = bdsm::default_piano_key(note, fs);
  k.spec.unison = unison;
  k.spec.substeps = K;
  k.spec.hammer.felt_lambda_s_m = lambda;
  k.spec.damper = bdsm::default_piano_damper(note);
  k.damped = damped && k.spec.damper.has_damper;
  if (!k.damped) k.spec.damper.has_damper = false;
  k.K = K;
  k.unison = unison;
  const double fsf = K * fs;
  const int ns = k.strings();
  const int P = k.damped ? 3 : 2;
  int total = 0;
  for (int s = 0; s < ns; ++s)
    total += bdsm::string_mode_count(bdsm::StringKey<T>::polarized(k.spec, s / 2, s % 2), fs);
  typename bdsm::Cluster<T>::Capacity fc;
  fc.banks = 1;
  fc.strings = ns;
  fc.ports = 1 + ns;
  fc.junctions = 0;
  fc.contacts = unison;
  fc.terms = 3 * unison;
  fc.host_ports = 0;
  fc.substep_groups = 0;
  std::size_t bytes = bdsm::ModalBank<T>::required_bytes(1, 1) + bdsm::Cluster<T>::required_bytes(fc) +
                      bdsm::SubstepGroup<T>::required_bytes(total, K, k.damped ? total : 0) +
                      16 * bdsm::Arena::kAlign;
  for (int s = 0; s < ns; ++s)
    bytes += bdsm::CBString<T>::required_bytes(
        bdsm::string_mode_count(bdsm::StringKey<T>::polarized(k.spec, s / 2, s % 2), fs), P);
  k.arena = std::make_unique<bdsm::HeapArena>(bytes);
  bdsm::ModeCoeffs hc;
  if (k.hammer.init(*k.arena, 1, 1, fsf) != bdsm::Status::ok) return false;
  if (bdsm::design_rigid_body(k.spec.hammer.mass_kg, fsf, hc) != bdsm::Status::ok) return false;
  k.hammer.set_mode(0, hc);
  k.hammer.set_weight(0, 0, 1.0);
  k.hammer.prepare();
  const double pos[3] = {k.spec.hammer.strike_position, k.spec.pickup_position, k.spec.damper.position};
  for (int s = 0; s < ns; ++s) {
    const bdsm::StringPhysics sp = bdsm::StringKey<T>::polarized(k.spec, s / 2, s % 2);
    if (k.str[s].init(*k.arena, bdsm::string_mode_count(sp, fs), P, fsf) != bdsm::Status::ok) return false;
    if (bdsm::configure_cb_string(k.str[s], sp, std::span<const double>(pos, static_cast<std::size_t>(P))) !=
        bdsm::Status::ok)
      return false;
    if (k.spec.hammer.width_m > 0.0 && bdsm::set_span_port(k.str[s], sp, 0, k.spec.hammer.strike_position,
                                                           k.spec.hammer.width_m) != bdsm::Status::ok)
      return false;
    if (!k.damped) continue;
    k.c_full[s] =
        bdsm::damper_c_for_t60(sp, k.spec.damper.position, k.spec.damper.width_m, k.spec.damper.t60_s);
    if (bdsm::configure_damper(k.str[s], sp, 2, k.spec.damper, k.c_full[s]) != bdsm::Status::ok) return false;
  }
  if (k.fast.init(*k.arena, fc, fsf) != bdsm::Status::ok) return false;
  if (k.group.init(*k.arena, &k.fast, K, total, k.damped ? total : 0) != bdsm::Status::ok) return false;
  const int ph = k.fast.bank_port(k.fast.add_bank(&k.hammer), 0);
  const double theta = bdsm::hammer_tilt_rad(k.spec.hammer.horizontal_fraction);
  for (int i = 0; i < unison; ++i) {
    const int sv = k.fast.add_string(&k.str[2 * i]);
    const int sh = k.fast.add_string(&k.str[2 * i + 1]);
    if (sv < 0 || sh < 0) return false;
    const bdsm::Term row[3] = {{ph, 1.0},
                               {k.fast.string_port(sv, 0), -std::cos(theta)},
                               {k.fast.string_port(sh, 0), -std::sin(theta)}};
    k.con[i] = k.fast.add_contact(row, k.spec.hammer.felt_law());
    if (k.con[i] < 0) return false;
  }
  return true;
}

/// StringKey::strike with uneven unison onsets: the nearest string two host samples of travel
/// above the hammer, each contact's gap widened by off[i] host samples of travel more.
template <class T>
void strike_key(FuzzKey<T>& k, double speed, const double* off, double fs) {
  const double gap = 2.0 * speed / fs;
  double dmax = -std::numeric_limits<double>::infinity();
  for (int i = 0; i < k.unison; ++i) dmax = std::fmax(dmax, k.fast.contact_state(k.con[i]).compression);
  for (int i = 0; i < k.unison; ++i) {
    const double d = k.fast.contact_state(k.con[i]).compression;
    k.fast.set_contact_compression(k.con[i], d - dmax - gap - off[i] * speed / fs);
  }
  k.hammer.set_state(0, 0.0, speed);
}

/// Builds the scene of `seed` into `sc`, for duration_s at fs: its banks, strings, junctions and contacts and
/// their impulses; with_keys: one to three sub-stepped keys, on bridges joined to the banks, and their
/// events. `job`: what its cluster's jobs may use (the scene's draws are the same whatever it asks). False
/// if a part or prepare() refused (a topology of redundant rigid rows).
template <class T>
bool build_scene(Scene<T>& sc, std::uint64_t seed, double fs, double duration_s, bool with_keys = false,
                 const JobAsks& job = {}) {
  std::mt19937_64 rng(seed);
  std::uniform_real_distribution<double> uni(0.0, 1.0);
  auto irand = [&](int lo, int hi) { return std::uniform_int_distribution<int>(lo, hi)(rng); };
  // Wide banks and one-port elements draw from their own stream, so the rest of a scene draws
  // as it did before they existed (a wide bank's extra weights excepted).
  std::mt19937_64 erng(seed ^ 0x5DEECE66DULL);
  auto eirand = [&](int lo, int hi) { return std::uniform_int_distribution<int>(lo, hi)(erng); };

  const int n_banks = irand(1, kMaxFuzzBanks);
  for (int b = 0; b < n_banks; ++b) {
    const bool rigid = uni(rng) < 0.15;
    const int modes = rigid ? 1 : irand(1, 24);
    int ports = irand(1, kCommonFuzzPorts);
    if (std::uniform_real_distribution<double>(0.0, 1.0)(erng) < 0.08)
      ports = eirand(kCommonFuzzPorts + 1, kMaxFuzzPorts);
    const int elements = eirand(0, 1) == 0 ? 0 : eirand(1, kMaxFuzzElements);
    auto ob = std::make_unique<bdsmtest::OwnedBank<T>>(modes, ports, fs, elements);
    for (int n = 0; n < modes; ++n) {
      bdsm::ModeCoeffs c;
      const double mass = log_uniform(rng, 1e-4, 10.0);
      bdsm::Status st;
      if (rigid) {
        st = bdsm::design_rigid_body(mass, fs, c);
      } else {
        const double f = log_uniform(rng, 20.0, 0.45 * fs);
        const double sigma = uni(rng) < 0.2 ? 0.0 : bdsm::decay_from_t60(log_uniform(rng, 0.02, 60.0));
        st = bdsm::design_resonant_mode(f, sigma, mass, fs, c);
      }
      if (st != bdsm::Status::ok) return false;
      ob->bank.set_mode(n, c);
      for (int p = 0; p < ports; ++p) ob->bank.set_weight(p, n, 2.0 * uni(rng) - 1.0);
    }
    for (int i = 0; i < elements; ++i) {
      // R from 1 to 3000 kg/s (10% lossless), k_c from 1e3 to 1e8 N/m (10% none), m_c from
      // 0.1 to 100 g: from a soft, nearly free mass to the bridge's stiff high-band element.
      const double R = log_uniform(erng, 1.0, 3000.0) * (eirand(0, 9) == 0 ? 0.0 : 1.0);
      const double k = log_uniform(erng, 1e3, 1e8) * (eirand(0, 9) == 0 ? 0.0 : 1.0);
      const double m = log_uniform(erng, 1e-4, 0.1);
      bdsm::ModeCoeffs c;
      if (bdsm::design_bilinear_mode(m, R, k, fs, c) != bdsm::Status::ok) return false;
      if (ob->bank.set_element(i, eirand(0, ports - 1), c) != bdsm::Status::ok) return false;
    }
    ob->bank.prepare();
    sc.banks.push_back(std::move(ob));
  }

  const int n_strings = irand(0, kMaxFuzzStrings);
  for (int s = 0; s < n_strings; ++s) {
    bdsm::StringPhysics sp;
    sp.length_m = log_uniform(rng, 0.05, 2.0);
    sp.core_diameter_m = log_uniform(rng, 0.5e-3, 2e-3);
    sp.youngs_pa = uni(rng) < 0.3 ? 0.0 : 2e11;
    sp.b1 = uni(rng) < 0.2 ? 0.0 : log_uniform(rng, 0.05, 5.0);
    sp.b2 = uni(rng) < 0.2 ? 0.0 : log_uniform(rng, 1e-11, 1e-8);
    sp.max_modes = irand(4, 48);
    sp.tension_n = bdsm::string_tension_for_f0(sp, log_uniform(rng, 27.5, 4000.0));
    const int interior = irand(1, 2);
    auto os = std::make_unique<bdsmtest::OwnedString<T>>(bdsm::string_mode_count(sp, fs), interior, fs);
    double pos[2] = {0.02 + 0.96 * uni(rng), 0.02 + 0.96 * uni(rng)};
    if (bdsm::configure_cb_string(os->str, sp,
                                  std::span<const double>(pos, static_cast<std::size_t>(interior))) !=
        bdsm::Status::ok)
      return false;
    sc.strings.push_back(std::move(os));
  }

  // Sub-stepped keys, from their own stream (the host draws as in a plain scene).
  std::mt19937_64 krng(seed ^ 0x9E3779B97F4A7C15ULL);
  std::uniform_real_distribution<double> kuni(0.0, 1.0);
  auto kirand = [&](int lo, int hi) { return std::uniform_int_distribution<int>(lo, hi)(krng); };
  int key_strings = 0;
  if (with_keys) {
    const int n_keys = kirand(1, kMaxFuzzKeys);
    for (int i = 0; i < n_keys; ++i) {
      const int note = kirand(36, 108);
      const int K = kirand(1, 8);
      const int unison = kirand(1, 3);
      const bool damped = kuni(krng) < 0.5;
      const double lambda = log_uniform(krng, 0.1, 1.0);
      auto k = std::make_unique<FuzzKey<T>>();
      if (!build_key(*k, note, K, unison, damped, lambda, fs)) return false;
      key_strings += k->strings();
      // Its bridge: a new one, or the previous key's (keys on one segment).
      k->bridge = i > 0 && kuni(krng) < 0.4 ? sc.keys.back()->bridge : static_cast<int>(sc.bridges.size());
      if (k->bridge == static_cast<int>(sc.bridges.size())) {
        // A board's driving point: mass 5 g to 1 kg, resistance 50 to 5000 kg/s (the plate
        // impedance, about 400 kg/s, ADR-0001 question 6, within a factor of 10), stiffness 1e4 to
        // 1e7 N/m; two ports (the two polarizations' rows of a two-axis bridge, or one shared).
        auto ob = std::make_unique<bdsmtest::OwnedBank<T>>(1, 2, fs);
        bdsm::ModeCoeffs c;
        if (bdsm::design_physical_mode(log_uniform(krng, 5e-3, 1.0), log_uniform(krng, 50.0, 5000.0),
                                       log_uniform(krng, 1e4, 1e7), fs, c) != bdsm::Status::ok)
          return false;
        ob->bank.set_mode(0, c);
        ob->bank.set_weight(0, 0, 1.0);
        ob->bank.set_weight(1, 0, 1.0);
        ob->bank.prepare();
        sc.bridges.push_back(std::move(ob));
      }
      sc.keys.push_back(std::move(k));
    }
  }
  const int n_bridges = static_cast<int>(sc.bridges.size());

  // Room for every bank and string port as a solver port, and for each host's ports; and for the
  // bridges' ports and the junctions that join them to the random banks (two per bridge).
  constexpr int kPortRoom = kMaxFuzzBanks * kMaxFuzzPorts + 2 * kMaxFuzzStrings;
  typename bdsm::Cluster<T>::Capacity cap{.banks = n_banks + n_bridges,
                                          .strings = std::max(1, n_strings + key_strings),
                                          .ports = kPortRoom + 4 * n_bridges,
                                          .junctions = 6 + 2 * n_bridges,
                                          .contacts = kMaxFuzzContacts,
                                          .terms = 32 + 4 * n_bridges,
                                          .host_ports = kPortRoom + 2 * n_bridges,
                                          .substep_groups = static_cast<int>(sc.keys.size()),
                                          .max_participants = job.participants};
  if (job.forms) {  // room for every ask below
    cap.mode_ranges = 4 * (n_banks + n_bridges + n_strings);
    cap.port_ranges = 4 * (n_banks + n_bridges) + 3 * n_strings;
    cap.string_units = n_strings;
  }
  sc.oc = std::make_unique<bdsmtest::OwnedCluster<T>>(cap, fs);
  bdsm::Cluster<T>& cl = sc.oc->cluster;
  for (auto& b : sc.banks) cl.add_bank(&b->bank);
  for (auto& b : sc.bridges) cl.add_bank(&b->bank);  // banks n_banks on
  for (int s = 0; s < n_strings; ++s) {
    const int host = uni(rng) < 0.2 ? -1 : irand(0, n_banks - 1);
    const int hport = host >= 0 ? irand(0, sc.banks[static_cast<std::size_t>(host)]->bank.ports() - 1) : 0;
    const double r = uni(rng);
    const double w = r < 0.5 ? 1.0 : (r < 0.75 ? std::sqrt(0.1) : 0.1 + 0.9 * uni(rng));
    cl.add_string(&sc.strings[static_cast<std::size_t>(s)]->str, host, hport, w);
  }
  // Each key's strings on its bridge: both polarizations on port 0 (the vertical at weight 1, the
  // horizontal at sqrt(0.1), as StringKey's on its board), or the horizontal on port 1 at a weight
  // of 0.1 to 1 (a two-axis bridge's horizontal row).
  for (auto& kp : sc.keys) {
    FuzzKey<T>& k = *kp;
    const int gi = cl.add_substep_group(&k.group);
    if (gi < 0) return false;
    const bool shared = kuni(krng) < 0.5;
    const double wh = shared ? std::sqrt(k.spec.horizontal_admittance_factor) : 0.1 + 0.9 * kuni(krng);
    for (int s = 0; s < k.strings(); ++s) {
      k.host_bank[s] = n_banks + k.bridge;
      k.host_port[s] = s % 2 == 0 || shared ? 0 : 1;
      k.weight[s] = s % 2 == 0 ? 1.0 : wh;
      k.outer[s] = cl.add_substep_string(gi, s, k.host_bank[s], k.host_port[s], k.weight[s]);
      if (k.outer[s] < 0) return false;
    }
  }
  // Solver ports: a random selection of bank and string ports.
  std::vector<int> sports;
  for (int b = 0; b < n_banks; ++b)
    for (int p = 0; p < sc.banks[static_cast<std::size_t>(b)]->bank.ports(); ++p)
      if (uni(rng) < 0.6) {
        const int id = cl.bank_port(b, p);
        if (id >= 0) sports.push_back(id);
      }
  for (int s = 0; s < n_strings; ++s)
    for (int p = 0; p < sc.strings[static_cast<std::size_t>(s)]->str.interior_ports(); ++p)
      if (uni(rng) < 0.7) {
        const int id = cl.string_port(s, p);
        if (id >= 0) sports.push_back(id);
      }
  auto pick = [&]() {
    return sports[static_cast<std::size_t>(irand(0, static_cast<int>(sports.size()) - 1))];
  };
  if (!sports.empty()) {
    const int n_j = irand(0, 4);
    for (int j = 0; j < n_j; ++j) {
      bdsm::Term row[2];
      int count = 1;
      row[0] = {pick(), uni(rng) < 0.5 ? 1.0 : 0.3 + 1.2 * uni(rng)};
      if (sports.size() > 1 && uni(rng) < 0.85) {
        int other = pick();
        for (int tries = 0; other == row[0].port && tries < 8; ++tries) other = pick();
        if (other != row[0].port) {
          row[1] = {other, -(uni(rng) < 0.5 ? 1.0 : 0.3 + 1.2 * uni(rng))};
          count = 2;
        }
      }
      const std::span<const bdsm::Term> terms(row, static_cast<std::size_t>(count));
      if (uni(rng) < 0.3)
        cl.add_rigid(terms);
      else
        cl.add_spring_damper(terms, log_uniform(rng, 10.0, 1e7),
                             uni(rng) < 0.3 ? 0.0 : log_uniform(rng, 1e-3, 1e3));
    }
    const int n_c = irand(0, kMaxFuzzContacts);
    for (int c = 0; c < n_c && sports.size() > 1; ++c) {
      const int a = pick();
      int b2 = pick();
      for (int tries = 0; b2 == a && tries < 8; ++tries) b2 = pick();
      if (b2 == a) break;
      const bdsm::Term row[2] = {{a, 1.0}, {b2, -1.0}};
      const bdsm::ContactLaw law = bdsm::ContactLaw::from_reference(
          log_uniform(rng, 1.0, 2000.0), 1e-3, 1.5 + 2.0 * uni(rng), uni(rng) < 0.3 ? 0.0 : uni(rng));
      const int id = cl.add_contact(row, law);
      if (id >= 0) cl.set_contact_compression(id, (uni(rng) - 0.7) * 1e-3);
    }
  }
  // Each bridge joined to the random banks by up to two junctions (the first rigid at times, or
  // spring-dampers), so the keys play into T4's topology. A junction adds the far side's impedance
  // to the bridge's (with a lever ratio's square), so the bridge stays at least as heavy and
  // resistive. At most one rigid row per bridge: it holds the bridge's mode, which no other rigid
  // row holds, so it is never redundant (the bridge's two ports move alike, and a second rigid row
  // could tie them to one far port twice: prepare() refuses that).
  for (int b = 0; b < n_bridges; ++b) {
    const int n_j = kirand(0, 2);
    for (int j = 0; j < n_j; ++j) {
      const int ob = kirand(0, n_banks - 1);
      const bdsm::Term row[2] = {
          {cl.bank_port(n_banks + b, kirand(0, 1)), 1.0},
          {cl.bank_port(ob, kirand(0, sc.banks[static_cast<std::size_t>(ob)]->bank.ports() - 1)),
           -(kuni(krng) < 0.5 ? 1.0 : 0.3 + 1.2 * kuni(krng))}};
      if (row[0].port < 0 || row[1].port < 0) return false;
      if (kuni(krng) < 0.3 && j == 0)
        cl.add_rigid(row);
      else
        cl.add_spring_damper(row, log_uniform(krng, 10.0, 1e7),
                             kuni(krng) < 0.3 ? 0.0 : log_uniform(krng, 1e-3, 1e3));
    }
  }
  // One damper per damped key, on its strings, through the host's commit hook (StringKey's).
  int n_dampers = 0;
  for (const auto& k : sc.keys) n_dampers += k->damped ? 1 : 0;
  if (n_dampers > 0) {
    sc.driver_arena =
        std::make_unique<bdsm::HeapArena>(bdsm::DamperDriver<T>::required_bytes(cap.strings, n_dampers));
    sc.driver = std::make_unique<bdsm::DamperDriver<T>>();
    if (sc.driver->init(*sc.driver_arena, cl, cap.strings, n_dampers) != bdsm::Status::ok) return false;
    int d = 0;
    for (auto& kp : sc.keys) {
      if (!kp->damped) continue;
      kp->damper = d++;
      for (int s = 0; s < kp->strings(); ++s)
        if (sc.driver->add_string(kp->damper, kp->outer[s], &kp->str[s], kp->c_full[s]) != bdsm::Status::ok)
          return false;
    }
    sc.driver->attach();
  }
  // The plan's optional forms (JobAsks::forms), from their own stream: asks prepare() takes, or leaves
  // whole where the ask has nothing to cut (one port, one mode, a string with one-port elements).
  if (job.forms) {
    std::mt19937_64 frng(seed ^ 0xD1B54A32D192ED03ULL);
    auto firand = [&](int lo, int hi) { return std::uniform_int_distribution<int>(lo, hi)(frng); };
    for (int b = 0; b < n_banks + n_bridges; ++b)
      if (firand(0, 3) != 0 && cl.set_bank_ranges(b, firand(1, 4), firand(1, 4)) != bdsm::Status::ok)
        return false;
    for (int s = 0; s < n_strings; ++s) {
      const int form = firand(0, 2);
      if (form == 1 && cl.set_string_units(s, true) != bdsm::Status::ok) return false;
      if (form == 2 && cl.set_string_ranges(s, firand(1, 4), firand(1, 3)) != bdsm::Status::ok) return false;
    }
  }
  if (cl.prepare() != bdsm::Status::ok) return false;
  for (auto& kp : sc.keys)  // the hammers at rest, caught
    for (int i = 0; i < kp->unison; ++i)
      kp->fast.set_contact_compression(kp->con[i], -kp->spec.hammer.catch_distance_m);

  // Impulses: Poisson, about 10 per second, on any bank or string interior port.
  const int steps = static_cast<int>(duration_s * fs);
  const int n_in = 1 + std::poisson_distribution<int>(10.0 * duration_s)(rng);
  for (int i = 0; i < n_in; ++i) {
    typename Scene<T>::Input in{};
    in.step = i == 0 ? 0 : irand(0, steps - 1);
    in.to_string = n_strings > 0 && uni(rng) < 0.5;
    if (in.to_string) {
      in.owner = irand(0, n_strings - 1);
      in.port = irand(0, sc.strings[static_cast<std::size_t>(in.owner)]->str.interior_ports() - 1);
    } else {
      in.owner = irand(0, n_banks - 1);
      in.port = irand(0, sc.banks[static_cast<std::size_t>(in.owner)]->bank.ports() - 1);
    }
    in.effort = (uni(rng) < 0.5 ? -1.0 : 1.0) * log_uniform(rng, 1e-3, 1e2);
    sc.inputs.push_back(in);
  }

  // The keys' events: one to four strikes each (the first in the first 50 ms; some land while the
  // hammer is still on the strings), a damped key lifted at a strike or resting through it, then
  // released with a ramp staged at the control ticks (or held at a half-pedal value), lifted again
  // off the tick grid at times; and known efforts, about 8 per second per key.
  for (int ki = 0; ki < static_cast<int>(sc.keys.size()); ++ki) {
    const FuzzKey<T>& k = *sc.keys[static_cast<std::size_t>(ki)];
    const int n_strikes = kirand(1, 4);
    for (int j = 0; j < n_strikes; ++j) {
      KeyEvent e;
      e.key = ki;
      e.kind = KeyEvent::strike;
      e.step = j == 0 ? kirand(0, static_cast<int>(0.05 * fs)) : kirand(0, steps - 1);
      e.value = log_uniform(krng, 0.3, bdsm::HammerSpec::kMaxSpeedMps);
      for (double& o : e.off) o = 2.0 * kuni(krng);
      if (k.damped && kuni(krng) < 0.6) {  // B5: the lift at the note-on sample, before the throw
        KeyEvent l = e;
        l.kind = KeyEvent::lift;
        sc.key_events.push_back(l);
      }
      sc.key_events.push_back(e);
      if (kuni(krng) < 0.25) {  // a restrike 1-150 host samples later: often while in contact
        KeyEvent r = e;
        r.step = std::min(steps - 1, e.step + kirand(1, 150));
        r.value = log_uniform(krng, 0.3, bdsm::HammerSpec::kMaxSpeedMps);
        for (double& o : r.off) o = 2.0 * kuni(krng);
        sc.key_events.push_back(r);
      }
      if (!k.damped || kuni(krng) < 0.3) continue;
      // The release: a smoothstep ramp of 5-60 ms from 10-300 ms after the strike, or a half-pedal hold.
      const int release = e.step + static_cast<int>(log_uniform(krng, 0.01, 0.3) * fs);
      const bool half = kuni(krng) < 0.25;
      const double target = half ? 0.2 + 0.6 * kuni(krng) : 1.0;
      const int ramp = std::max(1, static_cast<int>(log_uniform(krng, 0.005, 0.06) * fs));
      for (int t = release; t <= release + ramp + bdsm::kControlPeriod && t < steps;
           t += bdsm::kControlPeriod) {
        const double x = std::clamp(static_cast<double>(t - release) / ramp, 0.0, 1.0);
        KeyEvent g;
        g.key = ki;
        g.kind = KeyEvent::engage;
        g.step = t;
        g.value = target * x * x * (3.0 - 2.0 * x);
        sc.key_events.push_back(g);
      }
      if (kuni(krng) < 0.3) {  // lifted again off the tick grid, during or after the release
        KeyEvent l;
        l.key = ki;
        l.kind = KeyEvent::lift;
        l.step = std::min(steps - 1, release + kirand(1, ramp + 400));
        sc.key_events.push_back(l);
      }
    }
    const int n_eff = std::poisson_distribution<int>(8.0 * duration_s)(krng);
    for (int j = 0; j < n_eff; ++j) {
      KeyEvent e;
      e.key = ki;
      e.step = kirand(0, steps - 1);
      const int what = kirand(0, 2);
      e.kind = what == 0 ? KeyEvent::fast_string_effort
                         : (what == 1 ? KeyEvent::hammer_effort : KeyEvent::host_string_effort);
      e.string = kirand(0, k.strings() - 1);
      e.port = kirand(0, k.str[e.string].interior_ports() - 1);
      e.value = (kuni(krng) < 0.5 ? -1.0 : 1.0) * log_uniform(krng, 1e-3, 30.0);
      sc.key_events.push_back(e);
    }
  }
  // In step order; at one step, as drawn (a lift before its strike).
  std::stable_sort(sc.key_events.begin(), sc.key_events.end(),
                   [](const KeyEvent& a, const KeyEvent& b) { return a.step < b.step; });
  return true;
}

}  // namespace bdsmtest::t4
