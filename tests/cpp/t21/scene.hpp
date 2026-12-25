#pragma once
// T21's scene library: the interface (ADR-0003 7.3 and 7.4; the P3 plan, P3.1). A scene builds its
// objects with the public API of the tree before P3 only, so that scripts/level0/scene_digest.cpp
// (Leg B) compiles it unchanged against the base tree and the working tree, and steps them serially
// one sample at a time: every cluster's step<Audit>(), every assembly's process<Audit>(..., 1).
// Each scene comes in three lengths (quick, tsan, full), each with its own event schedule (the TSan
// cut compresses the events, so that every event kind of the scene falls inside it).
//
// Consumers:
//   - Leg B's scene digest steps a scene serially (step<true> on odd samples) and hashes every
//     value the public accessors of Parts' objects show, after every sample;
//   - Leg A's driver (tests/cpp/t21: the records, the lockstep driver) steps it as the reference
//     and as the candidates, and records Parts' objects through ClusterTestAccess.
// A scene's events are data (Event), so that a driver can count them inside the threaded part of
// a run and apply them where a job's hooks fall. Templates on the sample type T: every scene runs
// in double and in float in one build.
//
// The job path's seams (the P3 plan, P3.3: Leg A's candidates, tests/cpp/t21/candidates.hpp). A
// candidate steps a scene's samples as jobs of up to kControlPeriod samples on an executor, so it
// needs what step() does split where a job's hooks fall, still written with the pre-P3 API:
//   - a cluster scene (stepped_cluster() not null): step() is that cluster's step<Audit>() and then
//     after_step(), the scene's own work around it (a catch, the FDN and the mics, an output); a
//     candidate binds the cluster and runs after_step() in the job's hook after each sample. An
//     external effort (an inside-job event) is staged for its sample rather than applied before
//     the job: takes_effort() says whether apply() would take it, applying nothing;
//   - an assembly scene (assembly() names it): step() is one process(..., 1) call into the scene's
//     call buffers, which hold kCallSamples samples, so that a candidate can make one process() call
//     per job; show(k) puts sample k of the last call where Parts' outputs read a sample, and its
//     observed doubles (process()'s observer: the outputs before their cast, P3.3 on) where
//     Parts::observed reads them.
// step() itself keeps its arithmetic: the same calls on the same objects in the same order, so Leg
// B's scene digest of it (which compiles this library against a tree from before P3) is unchanged.
// The scenes give their top-level clusters and assemblies a participant bound of
// kSceneParticipants (builders.hpp's set_participant_bound: a no-op on a tree whose Capacity has
// none), so that a candidate can bind an executor of up to that many participants.

#include <cstdint>
#include <memory>
#include <span>
#include <string_view>
#include <vector>

#include "bdsm/assemblies/bridge.hpp"
#include "bdsm/assemblies/bridge_key.hpp"
#include "bdsm/assemblies/dampers.hpp"
#include "bdsm/assemblies/high_band_tail.hpp"
#include "bdsm/assemblies/key_chord.hpp"
#include "bdsm/assemblies/string_key.hpp"
#include "bdsm/config.hpp"
#include "bdsm/junctions/cluster.hpp"
#include "bdsm/resonators/cb_string.hpp"
#include "bdsm/resonators/modal_bank.hpp"

namespace bdsm::t21 {

/// The longest process() call an assembly scene's buffers hold: a job's samples at most (a job never
/// crosses a control tick, so it runs at most kControlPeriod samples).
inline constexpr int kCallSamples = kControlPeriod;

/// The participant bound of every scene's top-level clusters and assemblies: the most participants
/// a candidate's executor may have (BDSM_T21_MAX_P allows up to 16). builders.hpp's
/// set_participant_bound sets it.
inline constexpr int kSceneParticipants = 16;

/// A scene's length: quick (ctest's default), the TSan cut and full (read-tests.md 3.4).
enum class Length : std::uint8_t { quick, tsan, full };

[[nodiscard]] constexpr const char* length_name(Length l) noexcept {
  switch (l) {
    case Length::quick:
      return "quick";
    case Length::tsan:
      return "tsan";
    case Length::full:
      return "full";
  }
  return "?";
}

/// "quick", "tsan" or "full" into l; false (l unchanged) for anything else.
[[nodiscard]] inline bool parse_length(std::string_view s, Length& l) noexcept {
  for (const Length x : {Length::quick, Length::tsan, Length::full}) {
    if (s == length_name(x)) {
      l = x;
      return true;
    }
  }
  return false;
}

/// What an event does. Its arguments (Event::a, b and value) are the kind's; each scene applies
/// the kinds it schedules (Scene::apply).
enum class EventKind : std::uint8_t {
  strike,              ///< key a struck at MIDI velocity `value` (a restrike too)
  damper,              ///< damper b of key a: engagement `value` in [0, 1] (Cluster host updates)
  damper_lift,         ///< damper b of key a lifted at once (DamperDriver::lift_now: one host update now)
  bank_effort,         ///< external effort `value` [N] on port b of bank a of the scene's own cluster
  string_effort,       ///< external effort `value` [N] on interior port b of string a of its own cluster
  retune,              ///< string a's tension times `value`, through the cluster's commit hook
  pedal,               ///< the damper of every key not held: engagement `value` (at the next tick)
  impedance,           ///< string a's port impedance Z times `value` (set_string_impedance: next tick)
  fast_bank_effort,    ///< external effort `value` [N] on port b of a bank of a sub-stepped group's fast
                       ///< cluster: a = fast_part(group, bank)
  fast_string_effort,  ///< the same on interior port b of its string: a = fast_part(group, string)
};
inline constexpr int kEventKinds = 10;

/// Event::a of an effort on a sub-stepped group's fast cluster: its group and, in it, the bank or the string.
[[nodiscard]] constexpr int fast_part(int group, int part) noexcept { return 16 * group + part; }
/// The group and the part of fast_part's a.
[[nodiscard]] constexpr int fast_group(int a) noexcept { return a / 16; }
[[nodiscard]] constexpr int fast_index(int a) noexcept { return a % 16; }

[[nodiscard]] constexpr const char* event_name(EventKind k) noexcept {
  switch (k) {
    case EventKind::strike:
      return "strike";
    case EventKind::damper:
      return "damper";
    case EventKind::damper_lift:
      return "damper_lift";
    case EventKind::bank_effort:
      return "bank_effort";
    case EventKind::string_effort:
      return "string_effort";
    case EventKind::retune:
      return "retune";
    case EventKind::pedal:
      return "pedal";
    case EventKind::impedance:
      return "impedance";
    case EventKind::fast_bank_effort:
      return "fast_bank_effort";
    case EventKind::fast_string_effort:
      return "fast_string_effort";
  }
  return "?";
}

/// One event of a scene's schedule, applied just before the step of sample `sample`.
struct Event {
  std::int64_t sample = 0;
  EventKind kind = EventKind::strike;
  int a = 0;
  int b = 0;
  double value = 0.0;
};

/// A DamperDriver a scene built, and the count of its cluster's strings (the driver's per-string
/// tables are read over them).
template <class T>
struct DamperPart {
  const DamperDriver<T>* driver = nullptr;
  int strings = 0;
};

/// The objects a scene shows, each list in a fixed order. Clusters, banks, strings, bridges, tails
/// and dampers are those the scene built itself (a sub-stepped group's fast cluster too, and a
/// bridge's board through the bridge); an assembly's own objects are reached through the
/// assembly. hammers lists the banks among them that are hammers (the census reads their
/// catches; they are hashed as banks), key_hammers the hammer a strike event's key a throws, by a
/// (nullptr, or a missing entry: not shown; the census tells a restrike of a caught hammer from one
/// in flight). The assemblies whose accessors include non-const ones only
/// (BridgeKey::string, StringKey::substep_group) are held non-const. Outputs: the last sample's
/// values of every output and telemetry buffer the scene renders into; audit_outputs those an
/// audited sample alone writes (a key's balance error: stale after a plain sample, like
/// last_audit()); observed the last sample's doubles an assembly's process() hands its observer (its
/// outputs before their cast to float: ADR-0003 2.4 item 9, a cast hides the differences of the
/// doubles it rounds), on a tree whose process() takes an observer (P3.3 on: scenes.hpp's
/// takes_observer), and empty on an older tree, which has no such doubles to show. T21's records
/// compare observed; Leg B's scene digest hashes it as a digest of its own, where it is not empty,
/// which digests.py compares where both trees show it.
template <class T>
struct Parts {
  std::vector<const Cluster<T>*> clusters;
  std::vector<const ModalBank<T>*> banks;
  std::vector<const CBString<T>*> strings;
  std::vector<const KeyChord<T>*> chords;
  std::vector<BridgeKey<T>*> bridge_keys;
  std::vector<StringKey<T>*> string_keys;
  std::vector<const TwoAxisBridge<T>*> bridges;
  std::vector<const HighBandTail<T>*> tails;
  std::vector<DamperPart<T>> dampers;
  std::vector<const ModalBank<T>*> hammers;
  std::vector<const ModalBank<T>*> key_hammers;
  std::vector<std::span<const float>> float_outputs;
  std::vector<std::span<const double>> double_outputs;
  std::vector<std::span<const double>> audit_outputs;
  std::vector<std::span<const double>> observed;
};

/// The assembly an assembly scene steps, mutable (Scene::assembly()): one of the three, or none (a
/// cluster scene).
template <class T>
struct AssemblyRef {
  BridgeKey<T>* bridge_key = nullptr;  ///< a BridgeKey's process(out0, out1, n, tel, ...)
  KeyChord<T>* chord = nullptr;        ///< a KeyChord's process(out, n, ...)
  StringKey<T>* string_key = nullptr;  ///< a StringKey's process(out, n, tel, ...)
};

/// The arguments of one process() call of an assembly scene, into the scene's call buffers
/// (kCallSamples samples each; Scene::begin_call()). Null where the scene's call passes null.
struct CallBuffers {
  float* out0 = nullptr;                                 ///< the output (a BridgeKey's channel 0)
  float* out1 = nullptr;                                 ///< a BridgeKey's channel 1
  const BridgeKeyTelemetry* bridge_telemetry = nullptr;  ///< a BridgeKey's telemetry
  const KeyTelemetry* key_telemetry = nullptr;           ///< a StringKey's telemetry
};

/// A built scene: its length's samples and events, its serial step, and its parts.
template <class T>
class Scene {
 public:
  Scene() = default;
  Scene(const Scene&) = delete;
  Scene& operator=(const Scene&) = delete;
  virtual ~Scene() = default;

  /// The scene's name (the digests and the driver's reports key on it): its entry's.
  [[nodiscard]] virtual const char* name() const noexcept = 0;
  /// Applies one of events() (the step of e.sample has not run yet). Returns whether the scene
  /// took it (a strike the key refused, for instance, returns false).
  virtual bool apply(const Event& e) noexcept = 0;
  /// One sample of the serial step: every cluster's step<Audit>(), every assembly's
  /// process<Audit>(..., 1), Audit = audit, writing the outputs Parts shows.
  virtual void step(bool audit) noexcept = 0;

  // -- The job path's seams (the file comment) --------------------------------------------------------------
  /// A cluster scene's cluster, mutable: step() is its step<Audit>() and then after_step(audit).
  /// nullptr for an assembly scene.
  [[nodiscard]] virtual Cluster<T>* stepped_cluster() noexcept { return nullptr; }
  /// A cluster scene's work after its cluster's step, as step() runs it (the catch, the FDN, the
  /// mics, the outputs); nothing by default.
  virtual void after_step(bool /*audit*/) noexcept {}
  /// Whether apply(e) would take e, an external effort (bank_effort, string_effort, or one on a sub-stepped
  /// group's fast cluster: its target's indices checked as apply() checks them), applying nothing; false for
  /// any other kind.
  [[nodiscard]] virtual bool takes_effort(const Event& /*e*/) const noexcept { return false; }
  /// An assembly scene's assembly, mutable; none for a cluster scene.
  [[nodiscard]] virtual AssemblyRef<T> assembly() noexcept { return {}; }
  /// An assembly scene's call buffers for one process() call of up to kCallSamples samples, made
  /// ready for the call (its drive buffer rewound, as step() rewinds it before each call).
  [[nodiscard]] virtual CallBuffers begin_call() noexcept { return {}; }
  /// Sample k (0 <= k < kCallSamples) of the last process() call, an `audited` one or not, shown
  /// where Parts' outputs read a sample (its audit outputs only when audited, which alone writes
  /// them), and y, its observed doubles (empty: none, a tree from before P3.3), where Parts::observed
  /// reads them.
  virtual void show(int /*k*/, bool /*audited*/, std::span<const double> /*y*/) noexcept {}

  [[nodiscard]] Length length() const noexcept { return length_; }
  [[nodiscard]] std::int64_t samples() const noexcept { return samples_; }
  /// The schedule, in sample order (events of one sample in the order they apply).
  [[nodiscard]] std::span<const Event> events() const noexcept { return events_; }
  [[nodiscard]] const Parts<T>& parts() const noexcept { return parts_; }

 protected:
  Length length_ = Length::quick;
  std::int64_t samples_ = 0;
  std::vector<Event> events_;
  Parts<T> parts_;
};

/// One entry of the library: a scene's name and its builder (nullptr if the scene could not be
/// built: a builder failing is a defect of the library, which its own test reports).
template <class T>
struct SceneEntry {
  const char* name;
  std::unique_ptr<Scene<T>> (*build)(Length length, std::uint64_t seed);
};

}  // namespace bdsm::t21
