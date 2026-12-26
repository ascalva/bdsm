#pragma once
// T21's scene library (scene.hpp): the piano proxy of ADR-0003's review (correctness lens),
// artifacts/m3-parallel/review-correctness/src/piano_proxy.inc, ported to the public API of the
// tree before P3 (its emu_* accessors are gone: the scenes read the public ones). The profile
// study's proxy (ADR-0003 3.1): typical's 472 strings on the stand-in two-axis bridge with its
// high-band elements, every damped string's dashpot engaged except the 8 held keys' (kHeldKeys),
// and hammer banks with Hunt-Crossley contacts on both polarizations of every unison string:
// on the 8 held keys only (23 contacts, 54 solver ports), or on all 88 keys (236 contacts, 560
// solver ports). The review's copy detunes the strings as BridgeKey does (StringKey::polarized:
// the table's unison and polarization detuning); the profile study's did not (both polarizations
// and every unison from ks.strings[u]). Every string's first mode starts at velocity 1e-3, every
// hammer at rest, its contacts at minus its catch distance. A strike throws a key's hammer as
// StringKey::strike does; the catch (the backcheck) runs after every sample, as the review's
// between-samples hook did. Asked for a pedal, a DamperDriver owns the dashpots, so that a scene can lower
// the dampers the pedal held up while the chord's contacts are live (ADR-0003 3.5's "during a pedal
// release").

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

#include "bdsm/assemblies/board_standin.hpp"
#include "bdsm/assemblies/bridge.hpp"
#include "bdsm/assemblies/dampers.hpp"
#include "bdsm/assemblies/piano_tables.hpp"
#include "bdsm/assemblies/standin_board.hpp"
#include "bdsm/assemblies/string_key.hpp"
#include "bdsm/junctions/cluster.hpp"
#include "bdsm/resonators/cb_string.hpp"
#include "bdsm/resonators/modal_bank.hpp"
#include "bdsm/resonators/mode_design.hpp"
#include "bdsm/resonators/string_layout.hpp"
#include "bdsm/resonators/string_modes.hpp"
#include "bdsm/rt/arena.hpp"

#include "t21/builders.hpp"

namespace bdsm::t21 {

template <class T>
struct ProxyPiano {
  static constexpr int kKeys = 88;
  static constexpr int kFirstNote = 21;

  struct Key {
    int note = 0;
    int unison = 0;
    ModalBank<T>* hammer = nullptr;
    int bank = -1;
    int contacts[3] = {-1, -1, -1};
    double catch_m = 0.01;
    HammerSpec spec;
    bool caught = true;
    bool has_hammer = true;
  };
  struct Rec {
    int note;
    int u;
    int pol;
    StringPhysics sp;
    DamperKeySpec dk;
    double c_full;
    double strike;
    bool held;
  };

  std::unique_ptr<HeapArena> arena;
  StandinBoard sb;
  TwoAxisBridge<T> br;
  StringLayout<T> layout;
  std::vector<std::unique_ptr<CBString<T>>> strings;
  std::vector<std::unique_ptr<ModalBank<T>>> hammers;
  Cluster<T> cluster;
  DamperDriver<T> drv;    ///< with a pedal: every damped string's dashpot, a damper per key (note - 21)
  std::vector<Key> keys;  // key note - 21
  bool ok = false;
  int n_contacts = 0;
  int n_hammers = 0;
  int board_bank = -1;

  /// all_hammers: a hammer on every key (else on the held keys only); detuned: the review's
  /// detuned unisons and polarizations (else the profile study's undetuned strings); participants:
  /// the cluster's participant bound (set_participant_bound; 1 leaves Capacity's default); options: the
  /// strings' form in the job path (builders.hpp's StringOptions: units, mode_ranges, port_ranges alone);
  /// pedal: drv drives the dashpots (it holds every damper engaged; a held key's dashpot starts lifted all
  /// the same, so leave the held keys' dampers alone, as DampedStrings' users do); order: the strings key by
  /// key, the damped first, or sorted by host row (the order A5's builder is to emit, whose rows are one or
  /// two pieces of a run each).
  ProxyPiano(bool all_hammers, bool detuned, int participants = 1, StringOptions options = {},
             bool pedal = false, StringOrder order = StringOrder::source) {
    const BoardStandinSpec spec = default_board_standin();
    std::vector<Rec> recs;
    for (int pass = 0; pass < 2; ++pass)
      for (int note = 21; note <= 108; ++note) {
        const StringKeySpec ks = default_piano_key(note, kSceneFs);
        const DamperKeySpec dk = default_piano_damper(note);
        if ((pass == 0) != dk.has_damper) continue;
        const bool held = held_key(note);
        for (int u = 0; u < ks.unison; ++u)
          for (int pol = 0; pol < 2; ++pol) {
            Rec r{note,
                  u,
                  pol,
                  detuned ? StringKey<T>::polarized(ks, u, pol) : ks.strings[u],
                  dk,
                  0.0,
                  ks.hammer.strike_position,
                  held};
            r.c_full = dk.has_damper ? damper_c_for_t60(r.sp, dk.position, dk.width_m, dk.t60_s) : 0.0;
            recs.push_back(r);
          }
      }
    for (int note = 21; note <= 108; ++note) {
      Key k;
      k.note = note;
      k.unison = default_piano_key(note, kSceneFs).unison;
      k.has_hammer = all_hammers || held_key(note);
      keys.push_back(k);
      if (k.has_hammer) {
        n_contacts += k.unison;
        ++n_hammers;
      }
    }
    typename StringLayout<T>::Capacity lc{static_cast<int>(recs.size()), 0, 4};
    // The piano's strings have the added partial, and a damper of two points. With a pedal they go without
    // the one and have one point, so that its dampers change the bridge's matrix (ProxyVariant::keys8_pedal).
    const auto modes_of = [pedal](const StringPhysics& sp) {
      return pedal ? string_mode_count(sp, kSceneFs) : string_bank_modes(sp, kSceneFs);
    };
    for (const Rec& r : recs) lc.modes += modes_of(r.sp);
    typename Cluster<T>::Capacity cap{.banks = 1 + n_hammers,
                                      .strings = static_cast<int>(recs.size()),
                                      .ports = n_hammers + 2 * n_contacts,
                                      .junctions = 0,
                                      .contacts = n_contacts,
                                      .terms = 3 * n_contacts,
                                      .host_ports = 32};
    if (participants != 1) set_participant_bound(cap, participants);
    set_string_room(cap, cap.strings, options);
    HeapArena probe(StandinBoard::required_bytes(spec));
    StandinBoard sizing;
    if (sizing.init(probe, spec) != Status::ok) return;
    const BoardDescription d0 = sizing.description();
    const std::size_t bytes = StandinBoard::required_bytes(spec) + TwoAxisBridge<T>::required_bytes(d0, 32) +
                              Cluster<T>::required_bytes(cap) + StringLayout<T>::required_bytes(lc) +
                              (pedal ? DamperDriver<T>::required_bytes(cap.strings, kKeys) : 0) +
                              88 * (ModalBank<T>::required_bytes(1, 1) + 256) + 65536;
    arena = std::make_unique<HeapArena>(bytes);
    if (sb.init(*arena, spec) != Status::ok) return;
    const BoardDescription d = sb.description();
    HighBandElement el[64];
    const int ne = default_high_band(d, kSceneFs, el);
    if (br.init(*arena, d, kSceneFs, std::span<const HighBandElement>(el, static_cast<std::size_t>(ne))) !=
        Status::ok)
      return;
    const auto port_of = [this](const Rec& r) {
      const int seg = sb.segment_of_note(r.note);
      return r.pol == 0 ? br.vertical_port(seg) : br.horizontal_port(seg);
    };
    if (order == StringOrder::by_row)
      std::stable_sort(recs.begin(), recs.end(),
                       [&port_of](const Rec& a, const Rec& b) { return port_of(a) < port_of(b); });
    if (layout.init(*arena, lc) != Status::ok) return;
    if (cluster.init(*arena, cap, kSceneFs) != Status::ok) return;
    if (pedal && drv.init(*arena, cluster, cap.strings, kKeys) != Status::ok) return;
    board_bank = cluster.add_bank(&br.board());
    for (Key& k : keys) {
      if (!k.has_hammer) continue;
      const StringKeySpec ks = default_piano_key(k.note, kSceneFs);
      auto h = std::make_unique<ModalBank<T>>();
      if (h->init(*arena, 1, 1, kSceneFs) != Status::ok) return;
      ModeCoeffs hc;
      if (design_rigid_body(ks.hammer.mass_kg, kSceneFs, hc) != Status::ok) return;
      h->set_mode(0, hc);
      h->set_weight(0, 0, 1.0);
      h->prepare();
      k.hammer = h.get();
      k.bank = cluster.add_bank(h.get());
      k.spec = ks.hammer;
      k.catch_m = ks.hammer.catch_distance_m;
      hammers.push_back(std::move(h));
    }
    std::vector<int> sidx(89 * 3 * 2, -1);
    for (const Rec& r : recs) {
      auto str = std::make_unique<CBString<T>>();
      const int m = modes_of(r.sp);
      const bool port = r.dk.has_damper;
      const int ports = port ? (pedal ? 2 : 3) : 1;
      if (str->init(layout, m, ports, kSceneFs) != Status::ok) return;
      const double pos[3] = {r.strike, r.dk.position, r.dk.position};
      // The bridge's rate brings the added partial, and the level of the end weights that belongs to that
      // rate (string_modes.hpp). The pedal's strings have neither.
      if (configure_cb_string(*str, r.sp, std::span<const double>(pos, static_cast<std::size_t>(ports)),
                              pedal ? 0.0 : kSceneFs) != Status::ok)
        return;
      const int idx = cluster.add_string(str.get(), board_bank, port_of(r), 1.0);
      if (idx < 0) return;
      if (port) {
        if (configure_damper(*str, r.sp, 1, r.dk, r.c_full, !pedal) != Status::ok) return;
        if (pedal && drv.add_string(r.note - kFirstNote, idx, str.get(), r.c_full) != Status::ok) return;
        if (str->set_dashpot((r.held ? 0.0 : 1.0) * r.c_full) != Status::ok) return;
      }
      sidx[static_cast<std::size_t>(((r.note - 21) * 3 + r.u) * 2 + r.pol)] = idx;
      strings.push_back(std::move(str));
    }
    for (Key& k : keys) {
      if (!k.has_hammer) continue;
      const StringKeySpec ks = default_piano_key(k.note, kSceneFs);
      const int ph = cluster.bank_port(k.bank, 0);
      for (int u = 0; u < k.unison; ++u) {
        const int sv = sidx[static_cast<std::size_t>(((k.note - 21) * 3 + u) * 2 + 0)];
        const int sh = sidx[static_cast<std::size_t>(((k.note - 21) * 3 + u) * 2 + 1)];
        Term row[3];
        TwoAxisBridge<T>::hammer_row(ph, cluster.string_port(sv, 0), cluster.string_port(sh, 0),
                                     ks.hammer.horizontal_fraction, row);
        k.contacts[u] = cluster.add_contact(row, ks.hammer.felt_law());
        if (k.contacts[u] < 0) return;
      }
    }
    if (pedal) drv.attach();
    if (!ask_string_forms(cluster, static_cast<int>(strings.size()), options)) return;
    if (cluster.prepare() != Status::ok) return;
    for (Key& k : keys)
      if (k.has_hammer)
        for (int u = 0; u < k.unison; ++u) cluster.set_contact_compression(k.contacts[u], -k.catch_m);
    for (auto& s : strings) s->bank().set_state(0, 0.0, 1e-3);
    ok = cluster.host_ports() == 32;
  }

  /// Key `note - 21`'s Key, or nullptr if that key has no hammer.
  [[nodiscard]] Key* key(int index) noexcept {
    if (index < 0 || index >= kKeys) return nullptr;
    Key& k = keys[static_cast<std::size_t>(index)];
    return k.has_hammer ? &k : nullptr;
  }

  /// Throw key k's hammer at speed v (StringKey::strike): the nearest string ends two samples of
  /// travel above the hammer.
  void strike(Key& k, double speed) noexcept {
    const double gap = 2.0 * speed / kSceneFs;
    double dmax = -1e300;
    for (int u = 0; u < k.unison; ++u)
      dmax = std::fmax(dmax, cluster.contact_state(k.contacts[u]).compression);
    for (int u = 0; u < k.unison; ++u) {
      const double dd = cluster.contact_state(k.contacts[u]).compression;
      cluster.set_contact_compression(k.contacts[u], dd - dmax - gap);
    }
    k.hammer->set_state(0, 0.0, speed);
    k.caught = false;
  }

  /// The backcheck after a sample: a hammer moving away whose every contact is past its catch
  /// distance is set to rest.
  void catch_all() noexcept {
    for (Key& k : keys) {
      if (!k.has_hammer || k.caught) continue;
      const double v = k.hammer->velocity(0);
      if (v >= 0.0) continue;
      bool far = true;
      for (int u = 0; u < k.unison; ++u)
        far = far && !(cluster.contact_state(k.contacts[u]).compression > -k.catch_m);
      if (far) {
        k.hammer->set_state(0, 0.0, 0.0);
        k.caught = true;
      }
    }
  }
};

}  // namespace bdsm::t21
