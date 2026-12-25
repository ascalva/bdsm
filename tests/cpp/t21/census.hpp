#pragma once
// T21's scene library (scene.hpp): what a run's events and physics did, counted (ADR-0003 7.4; the
// P3 plan, P3.1: "the driver counts the events inside the threaded part of each run and asserts
// them"; each length's TSan cut holds every event kind of its scene).
//   - EventCounts: a schedule's events by kind, over a range of samples (the threaded part of a
//     run, for instance), and the kinds it holds.
//   - Census: one run's counts, from the public API after every sample: the events the scene took
//     and refused by kind, restrikes, and what the physics did: samples with a live contact and the
//     most live at once, sub-stepped groups' fast-side runs (and samples with several groups
//     running), host updates, audited steps that booked parametric work, catches, samples with a
//     non-finite value (in a host row or a contact force: where any reaches in its step), and
//     restrikes of a hammer still in flight (Parts::key_hammers). Its phenomena() say which kinds of them a
//     run had, so that a test asserts that the TSan cut has every kind the quick and full runs have. It
//     allocates at construction only, never per sample.
// A sub-stepped group's contacts count through the group (their sub-steps in contact over the host
// step), since its fast cluster is not stepped on the idle path. KeyChord's hammers are private, so
// a chord's catches are not counted (the clusters' records show them to Leg A: ClusterTestAccess).

#include <bit>
#include <cmath>
#include <cstdint>
#include <limits>
#include <span>
#include <utility>
#include <vector>

#include "bdsm/junctions/cluster.hpp"
#include "bdsm/junctions/substep.hpp"
#include "bdsm/resonators/modal_bank.hpp"

#include "t21/scene.hpp"

namespace bdsm::t21 {

/// A set of event kinds: bit k for EventKind k.
[[nodiscard]] constexpr std::uint32_t kind_bit(EventKind k) noexcept {
  return std::uint32_t{1} << static_cast<unsigned>(k);
}

/// A schedule's events by kind.
struct EventCounts {
  std::int64_t n[kEventKinds] = {};

  [[nodiscard]] std::int64_t total() const noexcept {
    std::int64_t t = 0;
    for (const std::int64_t x : n) t += x;
    return t;
  }
  [[nodiscard]] std::int64_t of(EventKind k) const noexcept { return n[static_cast<int>(k)]; }
  /// The kinds with at least one event.
  [[nodiscard]] std::uint32_t kinds() const noexcept {
    std::uint32_t b = 0;
    for (int k = 0; k < kEventKinds; ++k)
      if (n[k] > 0) b |= std::uint32_t{1} << static_cast<unsigned>(k);
    return b;
  }
};

/// The events of `events` whose sample is in [begin, end), by kind.
[[nodiscard]] inline EventCounts count_events(
    std::span<const Event> events, std::int64_t begin = 0,
    std::int64_t end = std::numeric_limits<std::int64_t>::max()) noexcept {
  EventCounts c;
  for (const Event& e : events)
    if (e.sample >= begin && e.sample < end) ++c.n[static_cast<int>(e.kind)];
  return c;
}

/// What the physics of a run did (Census::phenomena), one bit each.
enum Phenomenon : std::uint32_t {
  kContact = 1u << 0,     ///< a live contact (force > 0; a group's: a sub-step in contact)
  kA6Run = 1u << 1,       ///< a sub-stepped group ran its fast side
  kA6Several = 1u << 2,   ///< two or more groups of one host ran their fast sides in one step
  kResolve = 1u << 3,     ///< a host step took more than one solve (A6's passes)
  kCatch = 1u << 4,       ///< a hammer caught (a moving hammer set to rest: +0, +0)
  kHostUpdate = 1u << 5,  ///< a host update committed (at a tick, or at once: lift_now)
  kParametric = 1u << 6,  ///< an audited step booked parametric work (a retune's)
  kRestrike = 1u << 7,    ///< a key struck again
  kNonfinite = 1u << 8,   ///< a non-finite value in a cluster's host rows or contact forces
};
inline constexpr int kPhenomena = 9;

[[nodiscard]] constexpr const char* phenomenon_name(int bit) noexcept {
  constexpr const char* names[kPhenomena] = {"contact",     "a6_run",     "a6_several", "resolve",  "catch",
                                             "host_update", "parametric", "restrike",   "nonfinite"};
  return bit >= 0 && bit < kPhenomena ? names[bit] : "?";
}

/// One run's counts (the file comment). Construct it on a built scene's parts, then call event()
/// for each event the run applies (before its sample's step) and sample() after every step.
template <class T>
class Census {
 public:
  explicit Census(const Parts<T>& p) {
    auto add_host = [this](const Cluster<T>* c) {
      if (c == nullptr || c->owned_by_host()) return;  // a fast cluster counts through its group
      for (const Host& h : hosts_)
        if (h.c == c) return;
      hosts_.push_back(Host{c, c->last_host_update()});
    };
    for (const Cluster<T>* c : p.clusters) add_host(c);
    for (const KeyChord<T>* ch : p.chords) add_host(&ch->cluster());
    for (BridgeKey<T>* k : p.bridge_keys) add_host(&std::as_const(*k).cluster());
    for (StringKey<T>* k : p.string_keys) add_host(&k->cluster());
    auto add_hammer = [this](const ModalBank<T>* b) {
      if (b == nullptr) return;
      for (const Hammer& h : hammers_)
        if (h.b == b) return;
      hammers_.push_back(Hammer{b, bits(b->position(0)), bits(b->velocity(0))});
    };
    for (const ModalBank<T>* b : p.hammers) add_hammer(b);
    for (BridgeKey<T>* k : p.bridge_keys) add_hammer(&std::as_const(k->hammer()));
    for (StringKey<T>* k : p.string_keys) add_hammer(&std::as_const(*k).hammer());
    key_hammer_.assign(kKeys, -1);
    for (std::size_t a = 0; a < p.key_hammers.size() && a < static_cast<std::size_t>(kKeys); ++a) {
      const ModalBank<T>* b = p.key_hammers[a];
      if (b == nullptr) continue;
      add_hammer(b);
      for (std::size_t i = 0; i < hammers_.size(); ++i)
        if (hammers_[i].b == b) key_hammer_[a] = static_cast<int>(i);
    }
    struck_.assign(kKeys, false);
  }

  /// An event the run applied before its sample's step; taken: what Scene::apply returned.
  void event(const Event& e, bool taken) noexcept {
    if (!taken) {
      ++refused;
      return;
    }
    ++applied.n[static_cast<int>(e.kind)];
    if (e.kind == EventKind::strike && e.a >= 0 && e.a < kKeys) {
      const auto a = static_cast<std::size_t>(e.a);
      if (struck_[a]) {
        ++restrikes;
        // The key's hammer as the last sample left it: at rest (+0, +0) once caught.
        const int h = key_hammer_[a];
        if (h >= 0) {
          const Hammer& hm = hammers_[static_cast<std::size_t>(h)];
          if (hm.q != 0 || hm.v != 0) ++restrikes_in_flight;
        }
      }
      struck_[a] = true;
    }
  }

  /// After a sample's step (audited: whether it was step<true>).
  void sample(bool audited) noexcept {
    ++samples;
    int live = 0;
    int running = 0;
    bool nonfinite = false;
    for (Host& h : hosts_) {
      const Cluster<T>& c = *h.c;
      for (int k = 0; k < c.contacts(); ++k) live += c.contact_state(k).force > 0.0 ? 1 : 0;
      for (int g = 0; g < c.substep_groups(); ++g) {
        const SubstepGroup<T>& grp = c.substep_group(g);
        if (grp.last_runs() > 0) ++running;
        const Cluster<T>* fast = grp.fast();
        const int nc = fast != nullptr ? fast->contacts() : 0;
        for (int k = 0; k < nc && k < SubstepGroup<T>::kMaxContacts; ++k)
          live += grp.contact_substeps(k) > 0 ? 1 : 0;
      }
      if (c.substep_groups() > 0 && c.substep_last_solves() > 1) ++resolve_samples;
      const HostUpdateReport& update = c.last_host_update();
      if (!same(update, h.last)) {
        ++host_updates;
        h.last = update;
      }
      if (audited && c.last_audit().parametric_work != 0.0) ++parametric_updates;
      // A non-finite value anywhere reaches the host rows in its step (a string's free reaction,
      // the rows' flows) or the contacts: O(rows + contacts), where energy() would be O(modes).
      for (int a = 0; a < c.host_ports() && !nonfinite; ++a) {
        const auto r = c.host_row(a);
        nonfinite = !std::isfinite(r.rhs) || !std::isfinite(r.r0h) || !std::isfinite(r.delta);
      }
      for (int k = 0; k < c.contacts() && !nonfinite; ++k)
        nonfinite = !std::isfinite(c.contact_state(k).force);
    }
    if (live > 0) ++contact_samples;
    if (live > max_live) max_live = live;
    if (running > 0) ++a6_samples;
    if (running > 1) ++a6_several_samples;
    if (nonfinite) ++nonfinite_samples;
    for (Hammer& h : hammers_) {
      const std::uint64_t q = bits(h.b->position(0));
      const std::uint64_t v = bits(h.b->velocity(0));
      if (q == 0 && v == 0 && (h.q != 0 || h.v != 0)) ++catches;
      h.q = q;
      h.v = v;
    }
  }

  /// The kinds of phenomena the run had (Phenomenon bits).
  [[nodiscard]] std::uint32_t phenomena() const noexcept {
    std::uint32_t b = 0;
    if (contact_samples > 0) b |= kContact;
    if (a6_samples > 0) b |= kA6Run;
    if (a6_several_samples > 0) b |= kA6Several;
    if (resolve_samples > 0) b |= kResolve;
    if (catches > 0) b |= kCatch;
    if (host_updates > 0) b |= kHostUpdate;
    if (parametric_updates > 0) b |= kParametric;
    if (restrikes > 0) b |= kRestrike;
    if (nonfinite_samples > 0) b |= kNonfinite;
    return b;
  }

  std::int64_t samples = 0;
  EventCounts applied;  ///< the events the scene took, by kind
  std::int64_t refused = 0;
  std::int64_t restrikes = 0;
  /// Restrikes of a key whose hammer (Parts::key_hammers) was not caught yet: still in flight.
  std::int64_t restrikes_in_flight = 0;
  std::int64_t contact_samples = 0;
  int max_live = 0;
  std::int64_t a6_samples = 0;
  std::int64_t a6_several_samples = 0;
  std::int64_t resolve_samples = 0;
  std::int64_t host_updates = 0;
  std::int64_t parametric_updates = 0;
  std::int64_t catches = 0;
  std::int64_t nonfinite_samples = 0;

 private:
  static constexpr int kKeys = 128;  // strike events' key indices counted for restrikes

  struct Host {
    const Cluster<T>* c;
    HostUpdateReport last;
  };
  struct Hammer {
    const ModalBank<T>* b;
    std::uint64_t q;
    std::uint64_t v;
  };

  static std::uint64_t bits(double x) noexcept { return std::bit_cast<std::uint64_t>(x); }
  // Two reports of the same host update (every field, bit for bit).
  static bool same(const HostUpdateReport& a, const HostUpdateReport& b) noexcept {
    return a.sample == b.sample && a.strings == b.strings && a.rows == b.rows &&
           a.rank_one_rows == b.rank_one_rows && a.woodbury_rows == b.woodbury_rows &&
           a.rebuilt_blocks == b.rebuilt_blocks && a.topology_rebuild == b.topology_rebuild &&
           a.junctions_refactored == b.junctions_refactored && a.contact_rows == b.contact_rows &&
           a.contact_diagonals == b.contact_diagonals && bits(a.min_denominator) == bits(b.min_denominator) &&
           bits(a.parametric_work) == bits(b.parametric_work);
  }

  std::vector<Host> hosts_;
  std::vector<Hammer> hammers_;
  std::vector<int> key_hammer_;  // strike events' key a: its hammer's index in hammers_ (-1: none)
  std::vector<bool> struck_;
};

/// A serial run of a scene's whole length with its census (step<true> on odd samples, as Leg B's
/// digest steps it). Returns the census; the scene is left at its last sample.
template <class T>
Census<T> run_census(Scene<T>& s) {
  Census<T> c(s.parts());
  const std::span<const Event> ev = s.events();
  std::size_t next = 0;
  for (std::int64_t k = 0; k < s.samples(); ++k) {
    for (; next < ev.size() && ev[next].sample == k; ++next) c.event(ev[next], s.apply(ev[next]));
    const bool audited = k % 2 == 1;
    s.step(audited);
    c.sample(audited);
  }
  return c;
}

}  // namespace bdsm::t21
