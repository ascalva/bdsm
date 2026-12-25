// The live set (cluster_live.hpp; ADR-0003 4.4). What must hold: a step that leaves resting hammers out of
// its loops gives the bits of a step over everything, signed zeros included, in every state, flow, force,
// counter and audit; a contact it leaves out could not have closed, whatever forces the solver tried; and
// what it does not compute is what the tests can fill in from the step's own terms. If any of it fails, the
// piano's sound depends on which keys happen to rest, and nothing else would show it: a contact left out one
// sample too long is a wrong strike, not a crash.
//
// How it is shown (ADR-0003 7.4's rows "P2 on/off" and "Active lists"):
//
//   on/off       two clusters built alike, one with the live set off (every loop over everything, the step as
//                it was before the live set), one with it on, stepped in lockstep and compared by T21's
//                records (t21/records.hpp): every bank, string, port, contact, host row and counter, every
//                sample, on bit patterns. On T21's scene library (the piano proxies, the wired scenes), and
//                on random scenes made for it (HammerScene), by the serial step and as jobs on threads; and
//                on such scenes whose thread takes and drops flush-to-zero between two steps, with hammers
//                that creep and strings that ring out among the smallest numbers (Run::modes, creeps); a
//                subnormal effort and a subnormal last force, which such a thread compares as zeros.
//   the bound    beside every solve of those runs, the exact can-close test of every contact left out
//                (Cluster::set_live_check): no disagreement; the same scenes with the full solve beside the
//                set (`shadow`): it gives no contact left out a force. For a string on a row that is shaken
//                as hard as it can be, under a damper that jumps: its energy and its port's flow stay within
//                what its key's certificate says, step by step. And a contact that a kick closes within one
//                step, which only its certificate foresees (KickedRest).
//   the marks    each change of a string between two steps clears the layout's mark of it, or is one that the
//                bound does not rest on.
//   refusals     what the bound does not hold for gets no certificate, however long it rests: modes that
//                could gain energy (in float, by the kernels' rounded T / 2 or their rounding as well), a
//                string made for another rate, numbers near the ends of the sample's type, a string changed
//                without its prepare() or with its bank's alone, a sub-stepped group's fast cluster
//                (gets_no_certificate).
//   coverage     the random scenes count what they met: keys that left and came back, for every reason there
//                is (each kind of change, a gap closed by the string's own motion, a certificate used up, a
//                solve that a key had to join), so that scenes that stop exercising one fail.
//
// The mutants M25a, M25b and M25c (a contact that can close stays out of the step) and M26 (an idle contact's
// compression frozen) are built from this file (tests/cpp/CMakeLists.txt): each must fail its cases. A longer
// run, or one seed: BDSM_LIVE_SCENES and BDSM_LIVE_SEED (the nightly takes 3000 scenes of each kind).

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <initializer_list>
#include <limits>
#include <memory>
#include <random>
#include <span>
#include <string>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/junctions/cluster.hpp"
#include "bdsm/junctions/substep.hpp"
#include "bdsm/resonators/cb_string.hpp"
#include "bdsm/resonators/modal_bank.hpp"
#include "bdsm/resonators/mode_design.hpp"
#include "bdsm/resonators/string_layout.hpp"
#include "bdsm/resonators/string_modes.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/rt/denormal.hpp"

#include "retune_util.hpp"
#include "t21/builders.hpp"
#include "t21/candidates.hpp"
#include "t21/driver.hpp"
#include "t21/records.hpp"
#include "t21/run_check.hpp"
#include "t21/scene.hpp"
#include "t21/scenes.hpp"

namespace {

using bdsm::ClusterTestAccess;
using bdsm::Status;
using bdsm::t21::Event;
using bdsm::t21::EventKind;
using bdsm::t21::kSanitized;
using bdsm::t21::Length;
using bdsm::t21::precision_name;
using bdsm::t21::ReferenceStepper;
using bdsm::t21::RunConfig;
using bdsm::t21::RunReport;
using bdsm::t21::SceneEntry;

// ===========================================================================================================
// T21's scenes, on against off
// ===========================================================================================================

/// What a run's live sets did.
struct LiveStats {
  int keys = 0;                     ///< keys that may leave, over the scene's clusters
  int most_idle = 0;                ///< the most idle at one time
  std::int64_t samples = 0;         ///< samples stepped
  std::int64_t idle_samples = 0;    ///< idle keys, summed over the samples
  std::uint64_t recalls = 0;        ///< keys that joined a solve
  std::uint64_t disagreements = 0;  ///< the exact test's

  [[nodiscard]] double mean_idle() const noexcept {
    return samples > 0 ? static_cast<double>(idle_samples) / static_cast<double>(samples) : 0.0;
  }
};

/// The serial step with its clusters' live sets in one mode, the exact test counting, watched.
template <class T>
class LiveStepper final : public ReferenceStepper<T> {
 public:
  using Mode = typename bdsm::Cluster<T>::LiveSet;
  using Check = typename bdsm::Cluster<T>::LiveCheck;
  LiveStepper(std::unique_ptr<bdsm::t21::Scene<T>> scene, Mode mode, LiveStats* stats)
      : ReferenceStepper<T>(std::move(scene)), stats_(stats) {
    if (this->error() != nullptr) return;
    for (const bdsm::Cluster<T>* c : bdsm::t21::top_clusters(this->scene().parts())) {
      bdsm::Cluster<T>& m = ClusterTestAccess::mutable_cluster(*c);
      m.set_live_set(mode);
      m.set_live_check(Check::count);
      clusters_.push_back(c);
    }
  }

 protected:
  void after_step(std::int64_t /*k*/) noexcept override {
    if (stats_ == nullptr) return;
    int keys = 0;
    int idle = 0;
    stats_->recalls = stats_->disagreements = 0;
    for (const bdsm::Cluster<T>* c : clusters_) {
      keys += c->live_set_keys();
      idle += c->idle_keys();
      stats_->recalls += c->live_recalls();
      stats_->disagreements += c->live_disagreements();
    }
    stats_->keys = std::max(stats_->keys, keys);
    stats_->most_idle = std::max(stats_->most_idle, idle);
    ++stats_->samples;
    stats_->idle_samples += idle;
  }

 private:
  std::vector<const bdsm::Cluster<T>*> clusters_;
  LiveStats* stats_;
};

/// One scene of T21's library, the live set off as the reference and in `mode` as the candidate.
template <class T>
RunReport against_off(const SceneEntry<T>& e, Length length, std::uint64_t seed, bdsm::t21::Audits audits,
                      typename bdsm::Cluster<T>::LiveSet mode, LiveStats& stats) {
  using Mode = typename bdsm::Cluster<T>::LiveSet;
  RunConfig cfg;
  cfg.scene = e.name;
  cfg.length = length;
  cfg.precision = precision_name<T>();
  cfg.seed = seed;
  cfg.ftz = seed % 2 == 0;
  cfg.segmentation = bdsm::t21::Segmentation{32, false};
  cfg.audits = audits;
  const auto make = [&e, length, seed](Mode m, LiveStats* st) {
    return [&e, length, seed, m, st]() -> std::unique_ptr<bdsm::t21::Stepper<T>> {
      return std::make_unique<LiveStepper<T>>(e.build(length, seed), m, st);
    };
  };
  return bdsm::t21::run_lockstep<T>(make(Mode::off, nullptr), make(mode, &stats), cfg);
}

/// Every scene of T21's library, on against off, plain and audited: at the quick length, or under a sanitizer
/// (CI's asan job is a debug build, more than 25 times slower) at the TSan cut, as T21's own checks.
template <class T>
void library_on_off() {
  const bdsm::t21::Sizes z = bdsm::t21::sizes_from_env(kSanitized, false);
  REQUIRE(z.error.empty());
  int with_keys = 0;
  for (const SceneEntry<T>& e : bdsm::t21::library<T>()) {
    if (!z.scene.empty() && z.scene != e.name) continue;
    std::uint64_t seed = 1;
    for (const auto audits : {bdsm::t21::Audits::plain, bdsm::t21::Audits::drawn}) {
      LiveStats st;
      const RunReport r = against_off<T>(e, z.length, seed++, audits, bdsm::Cluster<T>::LiveSet::on, st);
      std::printf(
          "[live] %-22s %-6s %-9s keys %2d, most idle %2d, mean %6.2f, joined %llu, disagreements %llu: %s\n",
          e.name, precision_name<T>(), bdsm::t21::audits_name(audits), st.keys, st.most_idle, st.mean_idle(),
          static_cast<unsigned long long>(st.recalls), static_cast<unsigned long long>(st.disagreements),
          r.ok ? "the same bits" : r.summary().c_str());
      std::fflush(stdout);
      INFO(r.summary());
      CHECK(r.ok);
      CHECK(st.disagreements == 0);
      if (st.keys == 0) break;  // no key to leave out: one run shows the lists over everything
      if (audits == bdsm::t21::Audits::plain) ++with_keys;
      CHECK(st.most_idle > 0);
    }
  }
  if (z.scene.empty()) CHECK(with_keys >= 5);  // the proxies: 8 and 88 hammers
}

// ===========================================================================================================
// Random scenes made for the live set
// ===========================================================================================================

constexpr double kFs = bdsm::t21::kSceneFs;

/// What a change to a scene between two samples does (HammerScene; the efforts, which a job takes inside, are
/// T21's own events).
enum class Change : int {
  strike,         ///< a hammer thrown at its strings, from wherever they are
  stop,           ///< a hammer set to rest where it is, in contact or not
  creep,          ///< a hammer given a speed of 1e-20 to 1e-9 m/s: its coordinate may stand still
  impedance,      ///< a string's port impedance staged (committed at the next tick)
  damper,         ///< a string's dashpot moved through the commit hook
  string_state,   ///< a string's mode set directly
  board_state,    ///< the board's mode set, the boundaries synchronized after it or not
  compression,    ///< a contact placed anew (set_contact_compression)
  synchronize,    ///< sync_boundaries() alone
  bare_dashpot,   ///< a dashpot's c set outside the commit hook, and every block rebuilt after it
  law,            ///< a contact's law changed
  refresh,        ///< refresh_hosts()
  prepare,        ///< prepare() again
  retune,         ///< a string's tension changed through the commit hook (new modes, prepared)
  poison,         ///< a NaN in a string's mode, near the end of the run
  bank_effort,    ///< a known effort on a bank's port (EventKind::bank_effort)
  string_effort,  ///< a known effort on a string's interior port (EventKind::string_effort)
};
constexpr int kChanges = 17;
constexpr const char* kChangeNames[kChanges] = {
    "strike",      "stop",        "creep",       "impedance",    "damper",       "string state",
    "board state", "compression", "synchronize", "bare dashpot", "law",          "refresh",
    "prepare",     "retune",      "NaN",         "bank effort",  "string effort"};

/// What a scene's run is: changes of every kind all along; a few strikes and then rest to the end; or changes
/// all along while the thread's floating-point mode changes too, IEEE or flush to zero, with creeps and
/// strings' states among the smallest numbers of the type (the serial step alone: a job takes one mode for
/// all of it).
enum class Run : std::uint8_t { changes, rest, modes };

/// The calling thread's subnormals flushed to zero, or kept.
void flush_to_zero(bool on) noexcept {
  static const std::uint64_t kept = bdsm::rt::read_fp_control();
  static const std::uint64_t flushed = [] {
    const bdsm::DenormalGuard guard;
    return bdsm::rt::read_fp_control();
  }();
  bdsm::rt::write_fp_control(on ? flushed : kept);
}

/// What the random scenes met with the live set on, summed over the scenes.
struct Coverage {
  std::int64_t samples = 0;         ///< samples stepped
  std::int64_t idle = 0;            ///< idle keys, summed over the samples
  std::int64_t left = 0;            ///< keys that left the live set
  std::int64_t returned = 0;        ///< keys that came back at a step's start
  std::int64_t joined = 0;          ///< keys that joined a solve
  std::int64_t renewed = 0;         ///< certificates renewed while their key stayed out
  std::int64_t joined_pressed = 0;  ///< steps in which one did and a contact had a force
  std::int64_t rest_pressed = 0;    ///< steps in which a contact of a hammer at rest had a force
  std::int64_t beside = 0;          ///< steps with a contact in force beside idle keys
  std::int64_t failed_beside = 0;   ///< failed solves in steps that began with idle keys
  std::int64_t ineligible = 0;      ///< hammers that may never leave
  std::int64_t disagreements = 0;   ///< the exact test's
  std::int64_t full_pressed = 0;    ///< contacts outside the set to which a full solve gave a force (shadow)
  std::int64_t past_end = 0;     ///< idle keys whose certificate the rows' motion, or live_least_, had passed
  std::int64_t fast_keys = 0;    ///< sub-stepped keys, summed over the scenes
  std::int64_t quiet = 0;        ///< quiet ones, summed over the samples
  std::int64_t quiet_left = 0;   ///< times one became quiet
  std::int64_t quiet_ended = 0;  ///< and was so no longer
  std::int64_t quiet_flying = 0;  ///< quiet steps with the hammer in flight
  std::int64_t runs = 0;          ///< steps of a sub-stepped key with runs
  /// The least of an idle contact's compression after a step over its certificate's floor: 0.6 or more.
  double nearest = std::numeric_limits<double>::infinity();
  std::array<std::int64_t, kChanges> on_idle{};  ///< changes to an idle key's parts, by kind
};

/// A small piano made to try the live set, as a T21 scene: a board of 3 to 24 modes of 0.3 g to 0.5 kg each,
/// so that the contacts' forces move its rows by anything from nothing to metres per second; 2 to 8 hammers
/// of one mode with one to three unison strings each, one or two polarizations, detuned, some with a dashpot,
/// in one string layout. A third of the keys are sub-stepped, at K = 1 to 6, now and then 7, which is never
/// quiet: a hammer, its contacts and its strings in a fast cluster of their own, most strings' two planes
/// alike. Now and then, parts whose keys may never leave: a hammer on arena strings, one whose
/// strings hang on no row, two contacts on one string, a stop under the board, and a chain of two 1 mg bodies
/// between stiff walls, whose solves fail and take the fallback. The hammers rest at gaps from 0.05 to 10 mm;
/// a backcheck catches them there after a strike. Everything is drawn from the seed, the run's changes too:
/// of every kind (Change), on every key, whether it plays, rests or is idle.
template <class T>
class HammerScene final : public bdsm::t21::Scene<T> {
 public:
  /// One hammer and what stands on it.
  struct Key {
    std::unique_ptr<bdsm::ModalBank<T>> hammer;
    std::unique_ptr<bdsm::Cluster<T>> fast;        ///< a sub-stepped key's fast cluster, else null
    std::unique_ptr<bdsm::SubstepGroup<T>> group;  ///< and its group
    int bank = -1;              ///< its hammer's index in the cluster that has it (sub-stepped: the fast one)
    std::vector<int> contacts;  ///< its contacts' indices there
    std::vector<int> strings;   ///< its strings' indices in the scene's cluster
    double gap = 0.0;           ///< where the backcheck catches it [m]
    bool caught = true;         ///< at rest since the backcheck or the start
    bool was_live = true;       ///< in the live set after the last step (coverage)
    std::int64_t step_end = 0;  ///< until which step its last certificate held (coverage)
  };

  /// The scene of `seed`, its cluster's live set in `mode` and its exact test counting, its run of kind
  /// `run`. `cov` (nullable) is added to as it steps. ok() tells whether everything could be built.
  HammerScene(std::uint64_t seed, std::int64_t samples, typename bdsm::Cluster<T>::LiveSet mode,
              Coverage* cov, Run run = Run::changes)
      : cov_(cov), run_(run), seed_(seed) {
    this->samples_ = samples;
    std::mt19937_64 rng(seed * 0x9E3779B97F4A7C15ULL + 11);
    build(rng);
    if (!ok_) return;
    schedule(rng, run);
    cluster_.set_live_set(mode);
    cluster_.set_live_check(bdsm::Cluster<T>::LiveCheck::count);
    this->parts_.clusters = {&cluster_};
  }

  [[nodiscard]] bool ok() const noexcept { return ok_; }

  // Scene's interface (t21/scene.hpp documents each).
  [[nodiscard]] const char* name() const noexcept override { return "hammers"; }
  bool apply(const Event& e) noexcept override {
    take_mode();
    const Change kind = change_of(e);
    note_event(e, kind);
    if (e.kind == EventKind::fast_bank_effort) {
      for (Key& key : keys_)
        if (key.group && group_of(key) == bdsm::t21::fast_group(e.a))
          key.fast->external_bank_effort(0, 0, e.value);
      return true;
    }
    if (kind == Change::bank_effort) {
      cluster_.external_bank_effort(e.a, e.b, e.value);
      return true;
    }
    if (kind == Change::string_effort) {
      cluster_.external_string_effort(e.a, e.b, e.value);
      return true;
    }
    change(kind, e.a % kTargets, e.b, e.value);
    return true;
  }
  void step(bool audit) noexcept override {
    take_mode();
    ++stepped_;
    if (audit)
      cluster_.template step<true>();
    else
      cluster_.template step<false>();
    after_step(audit);
  }
  [[nodiscard]] bdsm::Cluster<T>* stepped_cluster() noexcept override { return &cluster_; }
  [[nodiscard]] bool takes_effort(const Event& e) const noexcept override {
    // Asked once per effort by a job's candidate, in place of apply(): counted here for it.
    const Change kind = change_of(e);
    if (kind != Change::bank_effort && kind != Change::string_effort) return false;
    note_event(e, kind);
    return true;
  }
  /// The coverage, then the backcheck: a hammer that moves away from every one of its strings and is its gap
  /// from them is set to rest.
  void after_step(bool /*audit*/) noexcept override {
    note_step();
    for (Key& key : keys_) {
      if (key.caught || key.hammer->velocity(0) >= 0.0) continue;
      bool away = true;
      for (const int c : key.contacts) away = away && of(key).contact_state(c).compression <= -key.gap;
      if (!away) continue;
      key.hammer->set_state(0, 0.0, 0.0);
      key.caught = true;
    }
  }

 private:
  static constexpr int kTargets = 64;  ///< an event's a is 64 kind + target for a change between jobs

  /// Run::modes: the thread's floating-point mode for the coming sample and the changes before it, one for
  /// every 61 samples, a function of the seed and the sample alone. So the reference, stepped on the same
  /// thread a job's length ahead, makes its changes and its steps in the same modes.
  void take_mode() const noexcept {
    if (run_ != Run::modes) return;
    const std::uint64_t mixed = (seed_ + stepped_ / 61) * 0x9E3779B97F4A7C15ULL;
    flush_to_zero(((mixed ^ mixed >> 29U) >> 40U & 1U) != 0);
  }

  /// The cluster that has key's hammer and contacts.
  [[nodiscard]] bdsm::Cluster<T>& of(const Key& key) noexcept {
    return key.fast != nullptr ? *key.fast : cluster_;
  }
  [[nodiscard]] const bdsm::Cluster<T>& of(const Key& key) const noexcept {
    return key.fast != nullptr ? *key.fast : cluster_;
  }

  [[nodiscard]] static Change change_of(const Event& e) noexcept {
    if (e.kind == EventKind::bank_effort || e.kind == EventKind::fast_bank_effort) return Change::bank_effort;
    if (e.kind == EventKind::string_effort) return Change::string_effort;
    return static_cast<Change>(e.a / kTargets);
  }

  // -- Building ---------------------------------------------------------------------------------------------

  void build(std::mt19937_64& rng) {
    const auto uni = [&rng](double lo, double hi) {
      return lo + (hi - lo) * std::uniform_real_distribution<double>(0.0, 1.0)(rng);
    };
    const auto log_uni = [&uni](double lo, double hi) { return lo * std::pow(hi / lo, uni(0.0, 1.0)); };
    const auto irand = [&rng](int lo, int hi) { return std::uniform_int_distribution<int>(lo, hi)(rng); };
    const auto chance = [&uni](double p) { return uni(0.0, 1.0) < p; };

    // 1. The sizes.
    enum class Hung { layout, arena, loose, shared };
    struct Plan {
      int unison, pols, ports, modes;
      double f0, strike;
      Hung hung;
      int substeps;  ///< 0: the hammer steps at the host rate
    };
    const int rows = irand(2, 6);
    const int board_modes = irand(3, 24);
    const int n_keys = irand(2, 8);
    const double board_mass = log_uni(3e-4, 0.5);
    std::vector<Plan> plan;
    int n_strings = 0;
    int n_fast = 0;  // sub-stepped keys
    int layout_strings = 0;
    int layout_modes = 0;
    std::size_t bytes = 65536;
    for (int k = 0; k < n_keys; ++k) {
      Plan q{irand(1, 3),           irand(1, 2),    irand(1, 3),  irand(4, 32),
             log_uni(60.0, 1800.0), uni(0.08, 0.3), Hung::layout, 0};
      if (k > 0 && chance(0.12))
        q.hung = chance(0.5) ? Hung::arena : chance(0.5) ? Hung::loose : Hung::shared;
      else if (chance(0.33))
        q.substeps = chance(0.05) ? 7 : irand(1, 6);
      if (q.substeps > 0 && chance(0.6)) q.hung = Hung::arena;  // else in blocks
      plan.push_back(q);
      const int n = q.unison * q.pols;
      n_strings += n;
      n_fast += q.substeps > 0 ? 1 : 0;
      if (q.substeps > 0) {
        bytes += static_cast<std::size_t>(n) * bdsm::CBString<T>::required_bytes(q.modes, q.ports) +
                 bdsm::StringLayout<T>::required_bytes({n, n * q.modes, 4}) +
                 bdsm::Cluster<T>::required_bytes(fast_capacity(q.unison, q.pols)) +
                 bdsm::SubstepGroup<T>::required_bytes(n * q.modes, q.substeps, n * q.modes);
      } else if (q.hung == Hung::arena) {
        bytes += static_cast<std::size_t>(n) * bdsm::CBString<T>::required_bytes(q.modes, q.ports);
      } else {
        layout_strings += n;
        layout_modes += n * q.modes;
      }
    }
    const bool stop_under = chance(0.2);
    const int links = chance(0.25) ? 2 : 0;
    const typename bdsm::StringLayout<T>::Capacity lc{layout_strings, layout_modes, 4};
    typename bdsm::Cluster<T>::Capacity cap{.banks = 1 + n_keys + links,
                                            .strings = n_strings,
                                            .ports = n_keys + n_strings + 1 + links,
                                            .junctions = 0,
                                            .contacts = 4 * n_keys + 1 + links + 1,
                                            .terms = 12 * n_keys + 1 + 2 * links,
                                            .host_ports = rows,
                                            .substep_groups = n_fast};
    bdsm::t21::set_participant_bound(cap, bdsm::t21::kSceneParticipants);
    bytes += bdsm::ModalBank<T>::required_bytes(board_modes, rows) +
             bdsm::StringLayout<T>::required_bytes(lc) + bdsm::Cluster<T>::required_bytes(cap) +
             static_cast<std::size_t>(n_keys + links) * bdsm::ModalBank<T>::required_bytes(1, 1);
    arena_ = std::make_unique<bdsm::HeapArena>(bytes);
    if (board_.init(*arena_, board_modes, rows, kFs) != Status::ok ||
        (layout_strings > 0 && layout_.init(*arena_, lc) != Status::ok) ||
        cluster_.init(*arena_, cap, kFs) != Status::ok)
      return;
    // 2. The board: every mode has board_mass, its ports weights of both signs.
    for (int n = 0; n < board_modes; ++n) {
      bdsm::ModeCoeffs c;
      (void)bdsm::design_resonant_mode(log_uni(40.0, 6000.0), log_uni(2.0, 400.0), board_mass, kFs, c);
      board_.set_mode(n, c);
      for (int p = 0; p < rows; ++p) board_.set_weight(p, n, uni(-1.0, 1.0));
    }
    board_.prepare();
    (void)cluster_.add_bank(&board_);
    // 3. The keys: a hammer, its strings (the hammer's port 0, a dashpot on port 1 where there is one), its
    //    contacts.
    for (const Plan& q : plan) {
      Key key;
      const int K = q.substeps;
      const double fs = kFs * std::max(K, 1);  // the rate of the hammer, its strings' modes and contacts
      key.hammer = rigid_body(log_uni(2e-3, 1.2e-2), fs);
      if (key.hammer == nullptr) return;
      int gi = -1;
      if (K > 0) {
        key.fast = std::make_unique<bdsm::Cluster<T>>();
        key.group = std::make_unique<bdsm::SubstepGroup<T>>();
        const int n = q.unison * q.pols;
        if (key.fast->init(*arena_, fast_capacity(q.unison, q.pols), fs) != Status::ok ||
            key.group->init(*arena_, key.fast.get(), K, n * q.modes, n * q.modes) != Status::ok)
          return;
        gi = cluster_.add_substep_group(key.group.get());
        if (gi < 0) return;
        if (q.hung != Hung::arena) {
          fast_layouts_.push_back(std::make_unique<bdsm::StringLayout<T>>());
          if (fast_layouts_.back()->init(*arena_, {n, n * q.modes, 4}) != Status::ok) return;
        }
        if (cov_ != nullptr) ++cov_->fast_keys;
      }
      bdsm::Cluster<T>& cc = of(key);
      key.bank = cc.add_bank(key.hammer.get());
      key.gap = log_uni(5e-5, 1e-2);
      if (K == 0 && q.hung != Hung::layout && cov_ != nullptr) ++cov_->ineligible;
      const int hammer_port = cc.bank_port(key.bank, 0);
      const bdsm::ContactLaw law = bdsm::ContactLaw::from_reference(log_uni(5.0, 400.0), 1e-3, uni(1.6, 3.4),
                                                                    chance(0.3) ? 0.0 : log_uni(1e-3, 0.3));
      int shared_port = -1;
      for (int u = 0; u < q.unison; ++u) {
        bdsm::Term row[3] = {{hammer_port, 1.0}, {0, 0.0}, {0, 0.0}};
        const double theta = q.pols == 2 ? uni(0.05, 0.6) : 0.0;
        const bool alike = K > 0 && chance(0.8);  // the second plane's constants are the first one's
        bdsm::StringPhysics sp;
        double at[3] = {};
        for (int pol = 0; pol < q.pols; ++pol) {
          if (pol == 0 || !alike) {
            sp = bdsm::StringPhysics{};
            sp.length_m = uni(0.1, 1.2);
            sp.core_diameter_m = uni(0.8e-3, 1.2e-3);
            sp.max_modes = q.modes;
            sp.b1 = log_uni(0.1, 4.0);
            sp.tension_n = bdsm::string_tension_for_f0(sp, q.f0 * (1.0 + 2e-3 * (u + 0.3 * pol)));
            at[0] = q.strike;
            at[1] = uni(0.05, 0.9);
            at[2] = uni(0.05, 0.9);
          }
          const int modes = std::min(q.modes, bdsm::string_mode_count(sp, kFs));
          auto str = std::make_unique<bdsm::CBString<T>>();
          bdsm::StringLayout<T>* const layout = q.hung == Hung::arena ? nullptr
                                                : K > 0               ? fast_layouts_.back().get()
                                                                      : &layout_;
          if (modes < 1 || (layout == nullptr ? str->init(*arena_, modes, q.ports, fs)
                                              : str->init(*layout, modes, q.ports, fs)) != Status::ok)
            return;
          if (bdsm::configure_cb_string(
                  *str, sp, std::span<const double>(at, static_cast<std::size_t>(q.ports))) != Status::ok)
            return;
          const bool damped = q.ports > 1 && chance(0.7);
          if (damped && (str->set_dashpot_port(1) != Status::ok || str->prepare() != Status::ok ||
                         str->set_dashpot(chance(0.5) ? log_uni(1e-2, 30.0) : 0.0) != Status::ok))
            return;
          for (int n = 0; n < std::min(modes, 4); ++n)
            str->bank().set_state(n, 0.0, chance(0.6) ? log_uni(1e-4, 1.0) * uni(-1.0, 1.0) : 0.0);
          const int at_row = irand(0, rows - 1);
          const double weight = chance(0.3) ? uni(-1.0, 1.0) : 1.0;
          int in = -1;  // its index in the hammer's cluster
          int s = -1;   // and in the scene's
          if (K > 0) {
            in = cc.add_string(str.get());
            s = in < 0 ? -1 : cluster_.add_substep_string(gi, in, 0, at_row, weight);
          } else {
            s = in = cluster_.add_string(str.get(), q.hung == Hung::loose ? -1 : 0, at_row, weight);
          }
          if (s < 0) return;
          key.strings.push_back(s);
          tuning_.push_back({sp, {}});
          row[1 + pol] = {cc.string_port(in, 0), pol == 0 ? -std::cos(theta) : -std::sin(theta)};
          if (u == 0 && pol == 0) shared_port = row[1].port;
          dashed_.push_back(damped);
          strings_.push_back(std::move(str));
        }
        if (!add_contact(key, std::span<const bdsm::Term>(row, static_cast<std::size_t>(1 + q.pols)), law))
          return;
      }
      if (q.hung == Hung::shared) {  // a second felt on the first string: neither of its contacts may leave
        const bdsm::Term row[2] = {{hammer_port, 1.0}, {shared_port, -1.0}};
        if (!add_contact(key, row, law)) return;
      }
      keys_.push_back(std::move(key));
    }
    // 4. The stop under the board's first port, and the chain wall - body - body - wall (test_contact.cpp's
    //    "a stiff three-contact chain").
    if (stop_under) {
      const bdsm::Term row[1] = {{cluster_.bank_port(0, 0), 1.0}};
      stop_ = cluster_.add_contact(row, bdsm::ContactLaw::from_reference(200.0, 1e-4, 1.5, 0.05));
      if (stop_ < 0) return;
    }
    for (int i = 0; i < links; ++i) {
      links_.push_back(rigid_body(1e-6));
      if (links_.back() == nullptr) return;
      link_banks_.push_back(cluster_.add_bank(links_.back().get()));
      link_ports_.push_back(cluster_.bank_port(link_banks_.back(), 0));
    }
    std::vector<int> chain;
    if (links > 0) {
      const bdsm::Term rows3[4] = {
          {link_ports_[0], -1.0}, {link_ports_[0], 1.0}, {link_ports_[1], -1.0}, {link_ports_[1], 1.0}};
      chain.push_back(cluster_.add_contact(std::span<const bdsm::Term>(rows3, 1),
                                           bdsm::ContactLaw::from_reference(2000.0, 1e-3, 1.5, 0.0)));
      chain.push_back(cluster_.add_contact(std::span<const bdsm::Term>(rows3 + 1, 2),
                                           bdsm::ContactLaw::from_reference(2000.0, 1e-3, 2.5, 0.0)));
      chain.push_back(cluster_.add_contact(std::span<const bdsm::Term>(rows3 + 3, 1),
                                           bdsm::ContactLaw::from_reference(1000.0, 1e-3, 3.5, 0.0)));
      for (const int c : chain)
        if (c < 0) return;
    }
    // 5. The cluster, then the contacts' gaps, which prepare() leaves alone.
    cluster_.set_string_commit_hook(&HammerScene::commit, this);
    c_next_.assign(strings_.size(), 0.0);
    if (cluster_.prepare() != Status::ok) return;
    for (const Key& key : keys_)
      for (const int c : key.contacts) of(key).set_contact_compression(c, -key.gap * uni(1.0, 1.5));
    if (stop_ >= 0) cluster_.set_contact_compression(stop_, -log_uni(1e-6, 1e-3));
    for (const int c : chain) cluster_.set_contact_compression(c, 1e-5);
    if (links > 0) {
      links_[0]->set_state(0, 0.0, 0.5);
      links_[1]->set_state(0, 0.0, -0.5);
    }
    ok_ = true;
  }

  /// A sub-stepped key's fast cluster: its hammer, its strings unattached, one contact per unison string.
  static typename bdsm::Cluster<T>::Capacity fast_capacity(int unison, int pols) {
    return {.banks = 1,
            .strings = unison * pols,
            .ports = 1 + unison * pols,
            .contacts = unison,
            .terms = 3 * unison,
            .host_ports = 0};
  }

  /// A free body of `mass_kg` on one port at rate fs, ready to be added (null if it could not be made).
  std::unique_ptr<bdsm::ModalBank<T>> rigid_body(double mass_kg, double fs = kFs) {
    auto b = std::make_unique<bdsm::ModalBank<T>>();
    bdsm::ModeCoeffs c;
    if (bdsm::design_rigid_body(mass_kg, fs, c) != Status::ok || b->init(*arena_, 1, 1, fs) != Status::ok)
      return nullptr;
    b->set_mode(0, c);
    b->set_weight(0, 0, 1.0);
    b->prepare();
    return b;
  }

  bool add_contact(Key& key, std::span<const bdsm::Term> row, const bdsm::ContactLaw& law) {
    const int c = of(key).add_contact(row, law);
    if (c >= 0) key.contacts.push_back(c);
    return c >= 0;
  }

  /// The run's changes: of every kind now and then, strikes most often; or strikes in its first 2000 samples;
  /// or of every kind, a creep and a string's state now and then as small as T holds.
  void schedule(std::mt19937_64& rng, Run run) {
    const auto uni = [&rng](double lo, double hi) {
      return lo + (hi - lo) * std::uniform_real_distribution<double>(0.0, 1.0)(rng);
    };
    const auto log_uni = [&uni](double lo, double hi) { return lo * std::pow(hi / lo, uni(0.0, 1.0)); };
    const auto irand = [&rng](int lo, int hi) { return std::uniform_int_distribution<int>(lo, hi)(rng); };
    const auto chance = [&uni](double p) { return uni(0.0, 1.0) < p; };
    const auto sign = [&chance] { return chance(0.5) ? 1.0 : -1.0; };
    constexpr double kRates[kChanges] = {6e-3, 2e-3, 1e-3, 6e-3, 6e-3, 5e-4, 3e-4, 1e-3, 2e-4,
                                         5e-4, 5e-4, 2e-4, 1e-4, 3e-4, 0.0,  4e-3, 3e-3};
    const auto n_keys = static_cast<int>(keys_.size());
    const auto n_strings = static_cast<int>(strings_.size());
    const auto tiny = static_cast<double>(std::numeric_limits<T>::min());  // the smallest normal number
    const std::int64_t poison = chance(0.6) ? this->samples_ - irand(2, 200) : -1;
    for (std::int64_t t = 0; t < this->samples_; ++t)
      for (int k = 0; k < kChanges; ++k) {
        const auto kind = static_cast<Change>(k);
        if (!(kind == Change::poison ? t == poison : chance(kRates[k]))) continue;
        if (run == Run::rest && (kind != Change::strike || t >= 2000)) continue;
        Event e;
        e.sample = t;
        e.b = irand(0, 7);
        int target = irand(0, n_strings - 1);
        switch (kind) {
          case Change::strike:
            target = irand(0, n_keys - 1);
            e.value = log_uni(0.05, 12.0);
            break;
          case Change::stop:
            target = irand(0, n_keys - 1);
            break;
          case Change::creep:
            target = irand(0, n_keys - 1);
            e.value = log_uni(1e-20, 1e-9) * sign();
            if (run == Run::modes) e.value = tiny * log_uni(1e-7, 1e9) * sign();
            break;
          case Change::impedance:
            e.value = uni(0.9, 1.12);
            break;
          case Change::retune:
            e.value = uni(0.98, 1.02);
            break;
          case Change::damper:
          case Change::bare_dashpot:
            e.value = chance(0.3) ? 0.0 : log_uni(1e-2, 100.0);
            break;
          case Change::string_state:
          case Change::board_state:
            e.value = log_uni(1e-4, 5.0) * sign();
            if (run == Run::modes && kind == Change::string_state && chance(0.5))
              e.value = tiny * log_uni(1e-7, 1e9) * sign();
            break;
          case Change::compression:
            target = irand(0, n_keys - 1);
            e.value = chance(0.2) ? log_uni(1e-7, 1e-4) : -log_uni(1e-7, 1e-2);
            break;
          case Change::law:
            target = irand(0, n_keys - 1);
            e.value = log_uni(20.0, 200.0);
            break;
          case Change::synchronize:
          case Change::refresh:
          case Change::prepare:
          case Change::poison:
            break;
          case Change::bank_effort: {  // a board port, a hammer's, or the chain's
            const int on = irand(0, n_keys + static_cast<int>(links_.size()));
            const Key* const key =
                on >= 1 && on <= n_keys ? &keys_[static_cast<std::size_t>(on - 1)] : nullptr;
            const bool fast = key != nullptr && key->fast != nullptr;
            e.kind = fast ? EventKind::fast_bank_effort : EventKind::bank_effort;
            e.a = on == 0          ? 0
                  : fast           ? bdsm::t21::fast_part(group_of(*key), 0)
                  : key != nullptr ? key->bank
                                   : link_banks_[static_cast<std::size_t>(on - n_keys - 1)];
            e.b = on == 0 ? irand(0, board_.ports() - 1) : 0;
            e.value = (on == 0 ? log_uni(1e-3, 30.0) : log_uni(1e-6, 200.0)) * sign();
            this->events_.push_back(e);
            continue;
          }
          case Change::string_effort:
            e.kind = EventKind::string_effort;
            e.a = target;
            e.b = irand(0, strings_[static_cast<std::size_t>(target)]->interior_ports() - 1);
            e.value = log_uni(1e-4, 20.0) * sign();
            this->events_.push_back(e);
            continue;
        }
        e.kind = EventKind::strike;
        e.a = kTargets * k + target;
        this->events_.push_back(e);
      }
  }

  // -- Stepping ---------------------------------------------------------------------------------------------

  /// A change between two samples to key or string `at`; b picks a contact, a port or a mode, x is the
  /// kind's.
  void change(Change kind, int at, int b, double x) noexcept {
    bdsm::CBString<T>& str = *strings_[static_cast<std::size_t>(at) % strings_.size()];
    const auto s = static_cast<int>(static_cast<std::size_t>(at) % strings_.size());
    const bool dashed = dashed_[static_cast<std::size_t>(s)];
    Key& key = keys_[static_cast<std::size_t>(at) % keys_.size()];
    const int c = key.contacts[static_cast<std::size_t>(b) % key.contacts.size()];
    switch (kind) {
      case Change::strike: {  // as StringKey::strike throws it: the nearest string two samples away
        double nearest = -std::numeric_limits<double>::infinity();
        bdsm::Cluster<T>& cc = of(key);
        for (const int i : key.contacts) nearest = std::fmax(nearest, cc.contact_state(i).compression);
        for (const int i : key.contacts)
          cc.set_contact_compression(i, cc.contact_state(i).compression - nearest - 2.0 * x / kFs);
        key.hammer->set_state(0, 0.0, x);
        key.caught = false;
        break;
      }
      case Change::stop:
        key.hammer->set_state(0, key.hammer->position(0), 0.0);
        key.caught = true;
        break;
      case Change::creep:
        key.hammer->set_state(0, 1e-3, x);
        break;
      case Change::impedance:  // a sub-stepped string's is its group's (refused)
        (void)cluster_.set_string_impedance(s, str.Z() * x);
        break;
      case Change::retune:
        if (Tuning& t = tuning_[static_cast<std::size_t>(s)]; t.next.design(t.sp, x, str))
          (void)cluster_.stage_string_update(s);
        break;
      case Change::damper:
        if (!dashed) break;
        c_next_[static_cast<std::size_t>(s)] = x;
        (void)cluster_.stage_string_update(s);
        break;
      case Change::string_state:
        str.bank().set_state(b % str.bank().modes(), 1e-5 * x, x);
        break;
      case Change::board_state:
        board_.set_state(b % board_.modes(), 1e-5 * x, x);
        if (at % 2 == 0) cluster_.sync_boundaries();
        break;
      case Change::compression:
        of(key).set_contact_compression(c, x);
        break;
      case Change::synchronize:
        cluster_.sync_boundaries();
        break;
      case Change::bare_dashpot:  // alone it would reach the cluster in parts (CBString::set_dashpot)
        if (!dashed) break;
        (void)str.set_dashpot(x);
        (void)cluster_.refresh_hosts();
        break;
      case Change::law:
        (void)of(key).set_contact_law(c, bdsm::ContactLaw::from_reference(x, 1e-3, 2.0, 0.05));
        break;
      case Change::refresh:
        (void)cluster_.refresh_hosts();
        break;
      case Change::prepare:
        (void)cluster_.prepare();
        break;
      case Change::poison:
        str.bank().set_state(b % str.bank().modes(), 0.0, std::numeric_limits<double>::quiet_NaN());
        break;
      case Change::bank_effort:
      case Change::string_effort:
        break;  // apply()'s
    }
  }

  /// Coverage: whether event e, of this kind, falls on an idle key's parts (the board's fall on every key's).
  void note_event(const Event& e, Change kind) const noexcept {
    if (cov_ == nullptr) return;
    bool idle = false;
    switch (kind) {
      case Change::board_state:
      case Change::synchronize:
      case Change::refresh:
      case Change::prepare:
        idle = cluster_.idle_keys() > 0;
        break;
      case Change::bank_effort:
        for (std::size_t k = 0; k < keys_.size(); ++k) {
          const Key& key = keys_[k];
          const bool its = key.fast != nullptr ? e.kind == EventKind::fast_bank_effort &&
                                                     bdsm::t21::fast_group(e.a) == group_of(key)
                                               : e.kind == EventKind::bank_effort && e.a == key.bank;
          idle = idle || (its && is_idle(static_cast<int>(k)));
        }
        idle = idle || (e.kind == EventKind::bank_effort && e.a == 0 && cluster_.idle_keys() > 0);
        break;
      case Change::string_effort:
        idle = is_idle(key_of_string(e.a));
        break;
      case Change::impedance:
      case Change::damper:
      case Change::bare_dashpot:
      case Change::string_state:
      case Change::retune:
      case Change::poison:
        idle = is_idle(key_of_string(e.a % kTargets));
        break;
      default:
        idle = is_idle(e.a % kTargets);
        break;
    }
    if (idle) ++cov_->on_idle[static_cast<std::size_t>(kind)];
  }
  /// Coverage: what the step that has just ended met.
  void note_step() noexcept {
    if (cov_ == nullptr) return;
    Coverage& cov = *cov_;
    bool pressed = false;
    bool rest_pressed = false;
    std::int64_t back = 0;
    for (std::size_t k = 0; k < keys_.size(); ++k) {
      Key& key = keys_[k];
      const bool live = !is_idle(static_cast<int>(k));
      if (key.fast != nullptr) {  // a sub-stepped key: quiet, or not
        cov.quiet += live ? 0 : 1;
        cov.quiet_left += key.was_live && !live ? 1 : 0;
        cov.quiet_ended += !key.was_live && live ? 1 : 0;
        cov.quiet_flying += !live && key.hammer->velocity(0) != 0.0 ? 1 : 0;
        cov.runs += key.group->last_active() ? 1 : 0;
        key.was_live = live;
        for (const int c : key.contacts) pressed = pressed || key.fast->contact_state(c).force != 0.0;
        continue;
      }
      cov.idle += live ? 0 : 1;
      cov.left += key.was_live && !live ? 1 : 0;
      back += !key.was_live && live ? 1 : 0;
      if (!live) {
        const auto end =
            static_cast<std::int64_t>(ClusterTestAccess::live_key(cluster_, key.contacts[0]).step_end);
        cov.renewed += !key.was_live && end != key.step_end ? 1 : 0;
        key.step_end = end;
        const double motion_end = ClusterTestAccess::live_key(cluster_, key.contacts[0]).motion_end;
        cov.past_end += ClusterTestAccess::live_least(cluster_) > motion_end ||
                                ClusterTestAccess::live_motion(cluster_) > motion_end * (1.0 + 1e-12)
                            ? 1
                            : 0;
      }
      key.was_live = live;
      for (const int c : key.contacts) {
        const bdsm::ContactState& st = cluster_.contact_state(c);
        const bool force = st.force != 0.0;
        pressed = pressed || force;
        rest_pressed = rest_pressed || (force && key.caught);
        cov.full_pressed += !live && (force || st.active) ? 1 : 0;
        if (!live)
          cov.nearest = std::fmin(cov.nearest, st.compression / ClusterTestAccess::live_floor(cluster_, c));
      }
    }
    const auto joined = static_cast<std::int64_t>(cluster_.live_recalls() - recalls_);
    recalls_ = cluster_.live_recalls();
    ++cov.samples;
    cov.joined += joined;
    cov.returned += back > joined ? back - joined : 0;  // a key can join in the step after it left
    cov.joined_pressed += joined > 0 && pressed ? 1 : 0;
    cov.rest_pressed += rest_pressed ? 1 : 0;
    cov.beside += pressed && cluster_.idle_keys() > 0 ? 1 : 0;
    cov.failed_beside += cluster_.newton_failures() > failures_ && idle_before_ > 0 ? 1 : 0;
    cov.disagreements += static_cast<std::int64_t>(cluster_.live_disagreements() - disagreements_);
    failures_ = cluster_.newton_failures();
    disagreements_ = cluster_.live_disagreements();
    idle_before_ = cluster_.idle_keys();
  }
  /// Whether the key is outside the live set, or quiet.
  [[nodiscard]] bool is_idle(int key) const noexcept {
    const Key& k = keys_[static_cast<std::size_t>(key)];
    return k.fast != nullptr ? k.group->quiet() : !cluster_.contact_live(k.contacts[0]);
  }
  /// A sub-stepped key's group in the scene's cluster.
  [[nodiscard]] int group_of(const Key& key) const noexcept {
    for (int g = 0; g < cluster_.substep_groups(); ++g)
      if (&cluster_.substep_group(g) == key.group.get()) return g;
    return -1;
  }
  [[nodiscard]] int key_of_string(int s) const noexcept {
    for (std::size_t k = 0; k < keys_.size(); ++k)
      for (const int i : keys_[k].strings)
        if (i == s) return static_cast<int>(k);
    return 0;
  }
  static void commit(void* ctx, int s) noexcept BDSM_NONBLOCKING {
    auto& me = *static_cast<HammerScene*>(ctx);
    bdsm::CBString<T>& str = *me.strings_[static_cast<std::size_t>(s)];
    me.tuning_[static_cast<std::size_t>(s)].next.set(str);
    (void)str.set_dashpot(me.c_next_[static_cast<std::size_t>(s)]);
  }

  bool ok_ = false;
  Coverage* cov_ = nullptr;
  Run run_ = Run::changes;
  std::uint64_t seed_ = 0;
  std::uint64_t stepped_ = 0;  ///< samples stepped (Run::modes)
  std::unique_ptr<bdsm::HeapArena> arena_;
  bdsm::ModalBank<T> board_;
  bdsm::StringLayout<T> layout_;
  std::vector<std::unique_ptr<bdsm::CBString<T>>> strings_;
  /// A string's physics, and the tuning that its next commit sets.
  struct Tuning {
    bdsm::StringPhysics sp;
    bdsmtest::Retuned next;
  };
  std::vector<std::unique_ptr<bdsm::StringLayout<T>>> fast_layouts_;  ///< of sub-stepped keys in blocks
  std::vector<Tuning> tuning_;                                        ///< per string
  std::vector<bool> dashed_;                                          ///< per string: it has a dashpot port
  std::vector<double> c_next_;  ///< per string: the c its commit hook sets [kg/s]
  std::vector<Key> keys_;
  std::vector<std::unique_ptr<bdsm::ModalBank<T>>> links_;  ///< the chain's bodies, if there is one
  std::vector<int> link_banks_;                             ///< their indices in the cluster ...
  std::vector<int> link_ports_;                             ///< ... and their solver ports
  int stop_ = -1;                                           ///< the contact under the board, -1: none
  std::uint64_t recalls_ = 0;                               ///< the cluster's counters after the last step
  std::uint64_t failures_ = 0;
  std::uint64_t disagreements_ = 0;
  int idle_before_ = 0;       ///< idle keys after the last step
  bdsm::Cluster<T> cluster_;  // after its parts: it goes first
};

/// An integer from the environment (from 1 up), or `unset`.
int env_count(const char* name, int unset) {
  const char* v = std::getenv(name);
  return v != nullptr && *v != '\0' ? std::max(1, std::atoi(v)) : unset;
}

/// The configuration of a random scene's run: audited jobs drawn on two seeds of three, flush-to-zero on even
/// ones.
RunConfig hammers_config(std::uint64_t seed, const char* precision, Run run) {
  RunConfig cfg;
  cfg.scene = "hammers";
  cfg.precision = precision;
  cfg.seed = seed;
  cfg.ftz = seed % 2 == 0 && run != Run::modes;
  cfg.holds_mode = run != Run::modes;
  cfg.segmentation = bdsm::t21::Segmentation{seed % 5 == 0 ? 7 : 128, seed % 4 == 0};
  cfg.audits = seed % 3 == 0 ? bdsm::t21::Audits::plain : bdsm::t21::Audits::drawn;
  return cfg;
}

/// `scenes` random scenes (BDSM_LIVE_SCENES, from seed BDSM_LIVE_SEED on, for a longer run or one scene),
/// each stepped with the live set off as the reference, and in `mode` as the candidate: by the serial step,
/// or as jobs under `spec`. Every run must give the same bits, with no contact left out that could have
/// closed.
template <class T>
Coverage random_hammers(int scenes, std::int64_t samples, typename bdsm::Cluster<T>::LiveSet mode,
                        const bdsm::t21::CandidateSpec* spec = nullptr, Run run = Run::changes) {
  using Live = typename bdsm::Cluster<T>::LiveSet;
  using Scene = bdsm::t21::Scene<T>;
  Coverage cov;
  bdsm::t21::JobCoverage jobs;
  int wrong = 0;
  scenes = env_count("BDSM_LIVE_SCENES", scenes);
  const auto first = static_cast<std::uint64_t>(env_count("BDSM_LIVE_SEED", 1));
  for (std::uint64_t seed = first; seed < first + static_cast<std::uint64_t>(scenes); ++seed) {
    const auto scene = [seed, samples, run](Live m, Coverage* c) -> std::unique_ptr<Scene> {
      auto s = std::make_unique<HammerScene<T>>(seed, samples, m, c, run);
      return s->ok() ? std::move(s) : nullptr;
    };
    const bdsm::t21::StepperFactory<T> off = [&scene]() -> std::unique_ptr<bdsm::t21::Stepper<T>> {
      return std::make_unique<ReferenceStepper<T>>(scene(Live::off, nullptr));
    };
    bdsm::t21::StepperFactory<T> on = [&scene, mode, &cov]() -> std::unique_ptr<bdsm::t21::Stepper<T>> {
      return std::make_unique<LiveStepper<T>>(scene(mode, &cov), mode, nullptr);
    };
    if (spec != nullptr) {
      bdsm::t21::CandidateSpec one = *spec;
      one.seed = seed;
      on = bdsm::t21::candidate_of<T>([&scene, mode, &cov] { return scene(mode, &cov); }, one, &jobs);
    }
    const RunReport r = bdsm::t21::run_lockstep<T>(off, on, hammers_config(seed, precision_name<T>(), run));
    flush_to_zero(false);  // where Run::modes may have left it
    if (r.ok) continue;
    if (++wrong <= 5) FAIL_CHECK(r.failure);
  }
  CHECK(wrong == 0);
  CHECK(cov.disagreements == 0);
  CHECK(cov.past_end == 0);
  CHECK(cov.nearest >= 0.6);  // cluster_live.hpp's "The certificate": -0.6 keep at the closest
  std::printf(
      "[live] %d random scenes, %s%s: %lld samples, idle keys %.2f a sample, left %lld, renewed %lld, "
      "returned "
      "%lld, joined %lld (in %lld pressed steps), a resting hammer pressed in %lld steps, live beside idle "
      "in %lld, failed "
      "solves beside idle %lld, ineligible hammers %lld, an idle gap at %.3f of its floor at the least\n"
      "[live]   on idle keys:",
      scenes, precision_name<T>(), spec != nullptr ? ", as jobs" : "", static_cast<long long>(cov.samples),
      static_cast<double>(cov.idle) / static_cast<double>(std::max<std::int64_t>(cov.samples, 1)),
      static_cast<long long>(cov.left), static_cast<long long>(cov.renewed),
      static_cast<long long>(cov.returned), static_cast<long long>(cov.joined),
      static_cast<long long>(cov.joined_pressed), static_cast<long long>(cov.rest_pressed),
      static_cast<long long>(cov.beside), static_cast<long long>(cov.failed_beside),
      static_cast<long long>(cov.ineligible), cov.nearest);
  for (int k = 0; k < kChanges; ++k)
    std::printf(" %s %lld,", kChangeNames[k],
                static_cast<long long>(cov.on_idle[static_cast<std::size_t>(k)]));
  std::printf(
      "\n[live]   %lld sub-stepped keys: quiet %.2f a sample (%lld with a hammer in flight), became so %lld "
      "times, ended %lld, steps with runs %lld\n",
      static_cast<long long>(cov.fast_keys),
      static_cast<double>(cov.quiet) / static_cast<double>(std::max<std::int64_t>(cov.samples, 1)),
      static_cast<long long>(cov.quiet_flying), static_cast<long long>(cov.quiet_left),
      static_cast<long long>(cov.quiet_ended), static_cast<long long>(cov.runs));
  std::fflush(stdout);
  return cov;
}

// ===========================================================================================================
// The marks by which a changed string is seen
// ===========================================================================================================

/// Two strings of three ports in one layout on one body, stepped by a cluster: what a change to string 1
/// between two steps does to the layout's marks (StringLayout::untouched, segment_fresh).
template <class T>
void marks_tell_changes() {
  bdsm::HeapArena arena(std::size_t{1} << 18);
  bdsm::ModalBank<T> body;
  bdsm::StringLayout<T> layout;
  bdsm::CBString<T> str[2];
  bdsm::Cluster<T> cl;
  bdsm::ModeCoeffs rigid;
  REQUIRE(bdsm::design_rigid_body(1.0, kFs, rigid) == Status::ok);
  REQUIRE(body.init(arena, 1, 1, kFs) == Status::ok);
  REQUIRE(layout.init(arena, {2, 16, 3}) == Status::ok);
  REQUIRE(cl.init(arena, {.banks = 1, .strings = 2, .ports = 1, .terms = 1, .host_ports = 1}, kFs) ==
          Status::ok);
  body.set_mode(0, rigid);
  body.set_weight(0, 0, 1.0);
  const int host = cl.add_bank(&body);
  bdsm::StringPhysics sp;
  sp.max_modes = 8;
  sp.tension_n = bdsm::string_tension_for_f0(sp, 220.0);
  for (bdsm::CBString<T>& s : str) {
    const double at[2] = {0.12, 0.3};
    REQUIRE(s.init(layout, 8, 2, kFs) == Status::ok);
    REQUIRE(bdsm::configure_cb_string(s, sp, at) == Status::ok);
    REQUIRE(s.set_dashpot_port(1) == Status::ok);
    REQUIRE(cl.add_string(&s, host, 0) >= 0);
    s.bank().set_state(0, 0.0, 0.1);
  }
  REQUIRE(cl.prepare() == Status::ok);
  REQUIRE(cl.string_runs() == 1);
  CHECK_FALSE(layout.untouched(0, 2));  // no step yet
  bdsm::CBString<T>& s = str[1];
  bdsm::ModeCoeffs mode;
  REQUIRE(bdsm::design_resonant_mode(300.0, 5.0, 1e-3, kFs, mode) == Status::ok);
  const struct {
    const char* what;
    std::function<void()> change;
    bool seen;   ///< a change of what the live set's bound rests on
    bool modes;  ///< a change of the modes, which voids the precomputed free sums too
  } changes[] = {
      {"nothing", [] {}, false, false},
      {"a damper's c", [&] { REQUIRE(s.set_dashpot(2.0) == Status::ok); }, false, false},
      {"a mode's state", [&] { s.bank().set_state(2, 1e-6, 0.0); }, true, true},
      {"every mode's state", [&] { s.bank().clear(); }, true, true},
      {"a mode's coefficients", [&] { s.bank().set_mode(3, mode); }, true, true},
      {"a mode's weight", [&] { s.bank().set_weight(0, 3, 0.5); }, true, true},
      {"the boundary's state", [&] { s.set_boundary_state(0.0, 0.0); }, true, false},
      {"the boundary's mass", [&] { s.set_boundary(1.01 * s.boundary_mass(), s.boundary_stiffness()); }, true,
       false},
      {"a port's psi", [&] { s.set_psi(0, 0.12); }, true, false},
      {"the dashpot's port", [&] { REQUIRE(s.set_dashpot_port(1) == Status::ok); }, true, false},
      {"prepare()", [&] { REQUIRE(cl.prepare() == Status::ok); }, true, false},
  };
  for (const auto& c : changes) {
    INFO(precision_name<T>() << ": " << c.what);
    REQUIRE(cl.prepare() == Status::ok);  // after a change that needs it
    cl.template step<false>();
    REQUIRE(layout.untouched(0, 2));
    REQUIRE(layout.segment_fresh(1));
    c.change();
    CHECK(layout.untouched(1, 1) == !c.seen);
    CHECK(layout.untouched(0, 2) == !c.seen);
    CHECK((layout.untouched(0, 1) || std::string(c.what) == "prepare()"));  // the other string is as it was
    if (!c.modes) CHECK((layout.segment_fresh(1) || std::string(c.what) == "prepare()"));
    if (c.modes) CHECK_FALSE(layout.segment_fresh(1));
  }
  // An audited step leaves no precomputed sums, but the strings as it left them.
  REQUIRE(cl.prepare() == Status::ok);
  cl.template step<true>();
  CHECK(layout.untouched(0, 2));
  CHECK_FALSE(layout.segment_fresh(0));
}

// ===========================================================================================================
// A resting contact closed within one step
// ===========================================================================================================

/// How a kick reaches the row: as a known effort on it, whose motion is in the rows' free changes, or as the
/// force of a hammer thrown at it, which the contact solve finds.
enum class Kick : std::uint8_t { effort, hammer };

/// What the kicks met.
struct KickCounts {
  std::int64_t kicks = 0;      ///< kicks given while the key was idle
  std::int64_t joined = 0;     ///< of them, those for which the key joined the kick's own step
  std::int64_t closed = 0;     ///< kicks that closed the resting contact in their own step
  std::int64_t touched = 0;    ///< and those that closed it within the 20 steps after
  std::int64_t wrong = 0;      ///< steps whose bits differ from the step over everything
  std::int64_t misjudged = 0;  ///< contacts left out that the exact test found able to close
  std::string first;           ///< the first difference, named
};

/// A body of 1 to 3 g, one string on it under a hammer that rests, and a second hammer over the body itself.
/// The string's port under the resting hammer is geared: its modes' weights are 10 to 300 times a string's
/// (its flow and its force stay a passive pair). A string's own port cannot close a contact within the step
/// in which its end is moved, because the wave takes time to arrive, so that everywhere else in this file a
/// watch on the gaps would do; here only a certificate foresees the contact, and the exact test shows it.
template <class T>
class KickedRest {
 public:
  explicit KickedRest(std::mt19937_64& rng) {
    const auto uni = [&rng](double lo, double hi) {
      return lo + (hi - lo) * std::uniform_real_distribution<double>(0.0, 1.0)(rng);
    };
    const auto log_uni = [&uni](double lo, double hi) { return lo * std::pow(hi / lo, uni(0.0, 1.0)); };
    bdsm::StringPhysics sp;
    sp.length_m = uni(0.1, 1.2);
    sp.core_diameter_m = uni(0.8e-3, 1.2e-3);
    sp.max_modes = std::uniform_int_distribution<int>(1, 32)(rng);
    sp.b1 = 1.0;
    sp.tension_n = bdsm::string_tension_for_f0(sp, log_uni(60.0, 1800.0));
    const int modes = std::min(sp.max_modes, bdsm::string_mode_count(sp, kFs));
    const double at[1] = {uni(0.08, 0.3)};
    body_kg_ = log_uni(1e-3, 3e-3);
    bool ok = layout_.init(arena_, {1, modes, 4}) == Status::ok &&
              cluster_.init(
                  arena_, {.banks = 3, .strings = 1, .ports = 4, .contacts = 2, .terms = 4, .host_ports = 1},
                  kFs) == Status::ok &&
              str_.init(layout_, modes, 1, kFs) == Status::ok &&
              bdsm::configure_cb_string(str_, sp, at) == Status::ok;
    const double gear = log_uni(10.0, 300.0);
    for (int n = 0; n < modes; ++n) str_.bank().set_weight(0, n, gear * str_.bank().weight(0, n));
    for (auto [bank, kg] :
         {std::pair<bdsm::ModalBank<T>*, double>{&body_, body_kg_}, {&rest_, 0.008}, {&thrown_, 0.004}}) {
      bdsm::ModeCoeffs c;
      ok = ok && bank->init(arena_, 1, 1, kFs) == Status::ok &&
           bdsm::design_rigid_body(kg, kFs, c) == Status::ok;
      if (!ok) return;
      bank->set_mode(0, c);
      bank->set_weight(0, 0, 1.0);
      bank->prepare();
    }
    const int row = cluster_.add_bank(&body_);
    const int rest = cluster_.add_bank(&rest_);
    const int thrown = cluster_.add_bank(&thrown_);
    const int s = cluster_.add_string(&str_, row, 0, 1.0);
    const bdsm::Term on_string[2] = {{cluster_.bank_port(rest, 0), 1.0}, {cluster_.string_port(s, 0), -1.0}};
    const bdsm::Term on_body[2] = {{cluster_.bank_port(thrown, 0), 1.0}, {cluster_.bank_port(row, 0), -1.0}};
    ok_ = ok &&
          cluster_.add_contact(on_string, bdsm::ContactLaw::from_reference(200.0, 1e-4, 2.0, 0.01)) == 0 &&
          cluster_.add_contact(on_body, bdsm::ContactLaw::from_reference(5000.0, 1e-4, 1.5, 0.0)) == 1 &&
          cluster_.prepare() == Status::ok;
    parts_.clusters = {&cluster_};
  }
  KickedRest(const KickedRest&) = delete;
  KickedRest& operator=(const KickedRest&) = delete;

  [[nodiscard]] bool ok() const noexcept { return ok_; }
  [[nodiscard]] bdsm::Cluster<T>& cluster() noexcept { return cluster_; }
  [[nodiscard]] const bdsm::t21::Parts<T>& parts() const noexcept { return parts_; }
  /// Everything at rest, the hammer `gap` from the string, the other 1 m from the body.
  void hush(double gap) noexcept {
    for (bdsm::ModalBank<T>* b : {&body_, &rest_, &thrown_}) b->set_state(0, 0.0, 0.0);
    for (int n = 0; n < str_.bank().modes(); ++n) str_.bank().set_state(n, 0.0, 0.0);
    cluster_.sync_boundaries();
    cluster_.set_contact_compression(0, -gap);
    cluster_.set_contact_compression(1, -1.0);
  }
  /// The kick for the next step: the body's speed changed by about `dv`, or the hammer at the body, closing
  /// within the step at speed |dv|.
  void kick(Kick how, double dv) noexcept {
    if (how == Kick::effort) {
      cluster_.external_bank_effort(0, 0, body_kg_ * dv * kFs);
      return;
    }
    thrown_.set_state(0, 0.0, std::fabs(dv));
    cluster_.set_contact_compression(1, -0.01 * std::fabs(dv) / kFs);
  }

 private:
  bool ok_ = false;
  double body_kg_ = 0.0;
  bdsm::HeapArena arena_{std::size_t{1} << 18};
  bdsm::ModalBank<T> body_, rest_, thrown_;
  bdsm::StringLayout<T> layout_;
  bdsm::CBString<T> str_;
  bdsm::Cluster<T> cluster_;
  bdsm::t21::Parts<T> parts_;
};

/// `scenes` of them, each hushed and kicked 40 times as `how` says, with the live set on against off.
template <class T>
KickCounts kicked_rests(Kick how, int scenes) {
  KickCounts n;
  for (int seed = 1; seed <= scenes; ++seed) {
    std::mt19937_64 rng(static_cast<std::uint64_t>(seed) * 0x9E3779B97F4A7C15ULL + 3);
    std::mt19937_64 same = rng;
    auto off = std::make_unique<KickedRest<T>>(rng);
    auto on = std::make_unique<KickedRest<T>>(same);
    if (!off->ok() || !on->ok()) {
      n.first = "seed " + std::to_string(seed) + ": the scene could not be built";
      ++n.wrong;
      return n;
    }
    off->cluster().set_live_set(bdsm::Cluster<T>::LiveSet::off);
    on->cluster().set_live_check(bdsm::Cluster<T>::LiveCheck::count);
    const bdsm::t21::Recorder<T> r_off(off->parts());
    const bdsm::t21::Recorder<T> r_on(on->parts());
    std::vector<std::uint64_t> a(r_off.slot_words(), 0);
    std::vector<std::uint64_t> b(r_off.slot_words(), 0);
    bdsm::t21::Comparison cmp;
    const auto uni = [&rng](double lo, double hi) {
      return lo + (hi - lo) * std::uniform_real_distribution<double>(0.0, 1.0)(rng);
    };
    std::int64_t k = 0;
    const auto step = [&] {
      r_off.fill_begin(a, k, false);
      r_on.fill_begin(b, k, false);
      off->cluster().template step<false>();
      on->cluster().template step<false>();
      r_off.fill_end(a, k, false);
      r_on.fill_end(b, k, false);
      bdsm::t21::compare_slot(r_off, std::span<const std::uint64_t>(a), std::span<const std::uint64_t>(b),
                              cmp);
      ++k;
      return off->cluster().contact_state(0).force != 0.0;
    };
    for (int kick = 0; kick < 40; ++kick) {
      const double gap = 5e-5 * std::pow(20.0, uni(0.0, 1.0));
      const double dv = std::pow(10.0, uni(-2.0, 0.58)) * (uni(0.0, 1.0) < 0.5 ? -1.0 : 1.0);
      off->hush(gap);
      on->hush(gap);
      for (int i = 0; i < 70; ++i) (void)step();  // a certificate refused is tried again after 64 steps
      if (on->cluster().idle_keys() == 0) continue;
      ++n.kicks;
      off->kick(how, dv);
      on->kick(how, dv);
      const std::uint64_t recalls = on->cluster().live_recalls();
      const bool closed = step();
      n.closed += closed ? 1 : 0;
      n.joined += on->cluster().live_recalls() > recalls ? 1 : 0;
      bool touched = false;
      for (int i = 0; i < 20; ++i) touched = step() || touched;
      n.touched += touched ? 1 : 0;
    }
    n.misjudged += static_cast<std::int64_t>(on->cluster().live_disagreements());
    if (cmp.passed()) continue;
    n.wrong += static_cast<std::int64_t>(cmp.differing_samples);
    if (n.first.empty())
      n.first = "seed " + std::to_string(seed) + ": " +
                (cmp.structure != nullptr ? std::string(cmp.structure) : bdsm::t21::describe(cmp.first));
  }
  return n;
}

template <class T>
void kicks_foreseen(int scenes) {
  for (const Kick how : {Kick::effort, Kick::hammer}) {
    const KickCounts n = kicked_rests<T>(how, scenes);
    std::printf(
        "[live] %d bodies kicked by %s, %s: %lld kicks beside an idle key, which joined the step of "
        "%lld; the resting contact closed in that step after %lld, soon after %lld\n",
        scenes, how == Kick::effort ? "an effort" : "a hammer", precision_name<T>(),
        static_cast<long long>(n.kicks), static_cast<long long>(n.joined), static_cast<long long>(n.closed),
        static_cast<long long>(n.touched));
    std::fflush(stdout);
    INFO(n.first);
    CHECK(n.wrong == 0);
    CHECK(n.misjudged == 0);
    CHECK(n.closed > 0);  // the case a certificate is for
  }
}

// ===========================================================================================================
// The certificate's bound, on a string shaken as hard as it allows
// ===========================================================================================================

/// How near a string's motion came to the bound of a certificate (cluster_live.hpp's "The certificate"), over
/// the steps of a run: 1 is on it.
struct BoundReach {
  double end = 0.0;     ///< the growth of y by the end's change, over J |delta| (the damper lifted)
  double damper = 0.0;  ///< the growth of y by the damper's drag, over D |vbar_b|
  double flow = 0.0;    ///< the modes' part of the port's flow, over W y
  double sum = 0.0;     ///< the growth of y over grow |w| times the growth of live_motion_
  /// The gap left after a step that began without the contact, over the gap its certificate keeps: 0.6 at the
  /// least, by the overview.
  double gap = std::numeric_limits<double>::infinity();
  std::int64_t idle = 0;      ///< steps that began without the contact
  std::int64_t restarts = 0;  ///< of them, those that started the cluster's sum again
  std::string wrong;          ///< the first step past the bound, named (empty: none)
};

/// One string of a layout on a body of 2 kg, which known efforts push about, under a hammer that rests: a
/// metre away on even seeds, so that its key is idle all along; on odd ones put back every 100 steps at a gap
/// of 1 um to 10 mm, so that its certificates are used up, or the string comes to meet it. Every step of the
/// run changes the body's speed by up to `most`, against the string's motion (what drives it hardest) four
/// times in five, within the greatest speed a certificate allows; the string's damper, where it has one,
/// jumps now and then to any value from 0 to 1e4 kg/s through the commit hook. After every step y = sqrt(2 E)
/// of the string's modes, in the frame of its end, must be within each part of the bound that the overview of
/// cluster_live.hpp derives, computed here from the string's own modes, and within what the cluster's sum
/// allows; and a contact that was idle must still have its part of the gap.
template <class T>
BoundReach shake_string(std::uint64_t seed, int samples) {
  using Access = ClusterTestAccess;
  BoundReach out;
  std::mt19937_64 rng(seed * 0x9E3779B97F4A7C15ULL + 5);
  const auto uni = [&rng](double lo, double hi) {
    return lo + (hi - lo) * std::uniform_real_distribution<double>(0.0, 1.0)(rng);
  };
  const auto log_uni = [&uni](double lo, double hi) { return lo * std::pow(hi / lo, uni(0.0, 1.0)); };
  // 1. The parts.
  bdsm::HeapArena arena(std::size_t{1} << 20);
  bdsm::ModalBank<T> body;
  bdsm::ModalBank<T> hammer;
  bdsm::StringLayout<T> layout;
  bdsm::CBString<T> str;
  bdsm::Cluster<T> cl;
  constexpr double kBody = 2.0;  // [kg]
  double c_next = 0.0;           // what the commit hook sets
  bdsm::StringPhysics sp;
  sp.length_m = uni(0.1, 1.2);
  sp.core_diameter_m = uni(0.8e-3, 1.2e-3);
  sp.max_modes = std::uniform_int_distribution<int>(1, 40)(rng);
  sp.b1 = log_uni(0.01, 4.0);
  sp.tension_n = bdsm::string_tension_for_f0(sp, log_uni(30.0, 2000.0));
  const int modes = std::min(sp.max_modes, bdsm::string_mode_count(sp, kFs));
  const int ports = std::uniform_int_distribution<int>(1, 3)(rng);
  const double at[3] = {uni(0.05, 0.5), uni(0.05, 0.95), uni(0.05, 0.95)};
  const double w = uni(0.0, 1.0) < 0.5 ? 1.0 : uni(-1.0, 1.0);
  bool ok = body.init(arena, 1, 1, kFs) == Status::ok && hammer.init(arena, 1, 1, kFs) == Status::ok &&
            layout.init(arena, {1, modes, 4}) == Status::ok &&
            cl.init(arena, {.banks = 2, .strings = 1, .ports = 2, .contacts = 2, .terms = 4, .host_ports = 1},
                    kFs) == Status::ok &&
            str.init(layout, modes, ports, kFs) == Status::ok &&
            bdsm::configure_cb_string(
                str, sp, std::span<const double>(at, static_cast<std::size_t>(ports))) == Status::ok;
  for (auto [bank, kg] : {std::pair<bdsm::ModalBank<T>*, double>{&body, kBody}, {&hammer, 0.01}}) {
    bdsm::ModeCoeffs c;
    ok = ok && bdsm::design_rigid_body(kg, kFs, c) == Status::ok;
    bank->set_mode(0, c);
    bank->set_weight(0, 0, 1.0);
    bank->prepare();
  }
  const bool damped = ports > 1;
  if (damped) ok = ok && str.set_dashpot_port(1) == Status::ok;
  const int row = cl.add_bank(&body);
  const int ham = cl.add_bank(&hammer);
  const int si = cl.add_string(&str, row, 0, w);
  const bdsm::Term terms[2] = {{cl.bank_port(ham, 0), 1.0}, {cl.string_port(si, 0), -1.0}};
  const int c = cl.add_contact(terms, bdsm::ContactLaw::from_reference(100.0, 1e-3, 2.5, 0.0));
  const auto commit = [](void* ctx, int) noexcept BDSM_NONBLOCKING {
    auto* const p = static_cast<std::pair<bdsm::CBString<T>*, double*>*>(ctx);
    (void)p->first->set_dashpot(*p->second);
  };
  std::pair<bdsm::CBString<T>*, double*> ctx{&str, &c_next};
  cl.set_string_commit_hook(commit, &ctx);
  ok = ok && si >= 0 && c >= 0 && cl.prepare() == Status::ok;
  if (!ok) {
    out.wrong = "seed " + std::to_string(seed) + ": the string could not be built";
    return out;
  }
  cl.set_contact_compression(c, -1.0);
  cl.set_live_set(bdsm::Cluster<T>::LiveSet::on);
  cl.set_live_check(bdsm::Cluster<T>::LiveCheck::count);
  // 2. The bound's constants, from the modes: J, D and W.
  const bdsm::ModalBank<T>& b = str.bank();
  const int beta = str.interior_ports();
  double j2 = 0.0;
  double w2 = 0.0;
  for (int n = 0; n < modes; ++n) {
    j2 += b.weight(beta, n) * b.weight(beta, n) / b.mass(n);
    w2 += b.weight(0, n) * b.weight(0, n) / b.mass(n);
  }
  const double J = std::sqrt(j2);
  const double W = std::sqrt(w2);
  const double T_ = 1.0 / kFs;
  const double D = damped ? 2.0 * std::sqrt(T_ / b.Y0(1, 1)) * std::fabs(str.psi(1)) : 0.0;
  const double eps = 4.0 * static_cast<double>(std::numeric_limits<T>::epsilon());
  // 3. The run.
  const double most = log_uni(1e-3, 2.0);
  const double near = seed % 2 == 1 ? log_uni(1e-6, 1e-2) : 0.0;  // the gap [m], 0: the metre
  double drag = 0.0;  // the speed the body is held near, where the damper drags the string [m/s]
  for (int k = 0; k < samples; ++k) {
    if (k % 200 == 0) {
      drag = uni(0.0, 1.0) < 0.5 ? 0.0 : uni(-3.8, 3.8);
      c_next = uni(0.0, 1.0) < 0.3 ? 0.0 : log_uni(1e-4, 1e4);
      if (damped) (void)cl.stage_string_update(si);
    }
    if (near > 0.0 && k % 100 == 0) {
      hammer.set_state(0, 0.0, 0.0);
      cl.set_contact_compression(c, -near);
    }
    const double f0 = body.flow_end(0);
    const double y0 = std::sqrt(2.0 * b.energy());
    double step = 0.0;  // the change asked of the body's speed
    if (drag != 0.0) {
      step = std::clamp(drag - f0, -0.5, 0.5);
    } else {
      step = most * uni(0.2, 1.0) * (w * b.flow_end(beta) > 0.0 ? -1.0 : 1.0);
      if (uni(0.0, 1.0) < 0.2) step = -step;
      if (std::fabs(f0 + step) > 3.8) step = -step;
    }
    cl.external_bank_effort(row, 0, kBody * step / T_);
    const bool idle = cl.idle_keys() == 1;
    const double sum0 = Access::live_motion(cl);
    cl.template step<false>();
    if (cl.idle_keys() == 1) {
      ++out.idle;
      out.gap = std::fmin(out.gap, cl.contact_state(c).compression / Access::live_floor(cl, c));
    }
    if (cl.contact_state(c).force != 0.0) continue;  // the hammer drives the string: not the bound's case
    const double y1 = std::sqrt(2.0 * b.energy());
    const double f1 = body.flow_end(0);
    const double change = std::fabs(w * (f1 - f0));
    const double mean = std::fabs(w * 0.5 * (f0 + f1));
    const bool engaged = damped && str.dashpot() > 0.0;
    const double tiny = eps * (y0 + J * (std::fabs(w * f0) + std::fabs(w * f1))) + 1e-15;
    // The bound's two parts, the port's flow, and the cluster's sum with the key's own constants.
    const double by_end = J * change;
    const double by_damper = engaged ? D * mean : 0.0;
    const double modal = std::fabs(b.flow_end(0));
    const auto& reach = Access::live_reach(cl, c, 1);
    const bool stayed = idle && cl.idle_keys() == 1;
    const double sum1 = Access::live_motion(cl);
    if (stayed && sum1 < sum0) ++out.restarts;  // it began this step at 0 again (kLiveSumMost)
    const double summed = stayed && reach.known
                              ? std::fabs(w) * reach.grow * (sum1 < sum0 ? sum1 : sum1 - sum0)
                              : std::numeric_limits<double>::infinity();
    if (y1 > y0 + by_end + by_damper + tiny || y1 > y0 + summed + tiny ||
        modal > W * y1 * (1.0 + eps) + 1e-15) {
      if (out.wrong.empty())
        out.wrong = "seed " + std::to_string(seed) + " step " + std::to_string(k) + ": y " +
                    std::to_string(y0) + " -> " + std::to_string(y1) + ", the end's part " +
                    std::to_string(by_end) + ", the damper's " + std::to_string(by_damper) + ", the sum's " +
                    std::to_string(summed) + ", the port's flow " + std::to_string(modal) + " of " +
                    std::to_string(W * y1);
      return out;
    }
    if (!engaged && by_end > 1e3 * tiny) out.end = std::fmax(out.end, (y1 - y0) / by_end);
    if (by_damper > 1e3 * tiny) out.damper = std::fmax(out.damper, (y1 - y0 - by_end) / by_damper);
    if (y1 > 1e3 * tiny) out.flow = std::fmax(out.flow, modal / (W * y1));
    if (std::isfinite(summed) && summed > 1e3 * tiny) out.sum = std::fmax(out.sum, (y1 - y0) / summed);
  }
  if (cl.live_disagreements() != 0) out.wrong = "seed " + std::to_string(seed) + ": the exact test disagreed";
  if (out.gap < 0.6)
    out.wrong = "seed " + std::to_string(seed) + ": a gap fell to " + std::to_string(out.gap);
  return out;
}

template <class T>
void bound_holds(int strings, int samples) {
  BoundReach best;
  int wrong = 0;
  for (int seed = 1; seed <= strings; ++seed) {
    const BoundReach r = shake_string<T>(static_cast<std::uint64_t>(seed), samples);
    if (!r.wrong.empty() && ++wrong <= 5) FAIL_CHECK(r.wrong);
    best.end = std::fmax(best.end, r.end);
    best.damper = std::fmax(best.damper, r.damper);
    best.flow = std::fmax(best.flow, r.flow);
    best.sum = std::fmax(best.sum, r.sum);
    best.gap = std::fmin(best.gap, r.gap);
    best.idle += r.idle;
    best.restarts += r.restarts;
  }
  CHECK(wrong == 0);
  CHECK(best.restarts > 3);
  std::printf(
      "[live] %d strings shaken, %s: nearest to the bound, the end's part %.4f, the damper's %.4f, a "
      "port's flow %.4f, the cluster's sum %.4f; the least gap %.4f of what a certificate keeps, over "
      "%lld idle steps, in %lld of which the sum started again\n",
      strings, precision_name<T>(), best.end, best.damper, best.flow, best.sum, best.gap,
      static_cast<long long>(best.idle), static_cast<long long>(best.restarts));
  std::fflush(stdout);
}

// ===========================================================================================================
// What gets no certificate
// ===========================================================================================================

/// One string of a layout, three interior ports, on a body, under a hammer that rests 1 mm away: a key that
/// leaves within a few steps, unless something is wrong with it.
template <class T>
struct RestingKey {
  bdsm::HeapArena arena{std::size_t{1} << 18};
  bdsm::ModalBank<T> body, hammer;
  bdsm::StringLayout<T> layout;
  bdsm::CBString<T> str;
  bdsm::Cluster<T> cl;
  bool ok = false;

  /// `edit` changes the string before prepare(); fs_string is the rate it is made for [Hz], fs the others'.
  explicit RestingKey(const std::function<void(bdsm::CBString<T>&)>& edit = {}, double fs_string = kFs,
                      double gap = 1e-3, double fs = kFs) {
    constexpr int kModes = 12;
    bdsm::StringPhysics sp;
    sp.length_m = 0.5;
    sp.max_modes = kModes;
    sp.tension_n = bdsm::string_tension_for_f0(sp, 300.0);
    const double at[3] = {0.12, 0.3, 0.45};
    ok = layout.init(arena, {1, kModes, 4}) == Status::ok &&
         cl.init(arena, {.banks = 2, .strings = 1, .ports = 2, .contacts = 1, .terms = 2, .host_ports = 1},
                 fs) == Status::ok &&
         str.init(layout, kModes, 3, fs_string) == Status::ok &&
         bdsm::configure_cb_string(str, sp, at) == Status::ok && str.set_dashpot_port(1) == Status::ok;
    for (auto [bank, kg] : {std::pair<bdsm::ModalBank<T>*, double>{&body, 0.5}, {&hammer, 0.008}}) {
      bdsm::ModeCoeffs c;
      ok =
          ok && bank->init(arena, 1, 1, fs) == Status::ok && bdsm::design_rigid_body(kg, fs, c) == Status::ok;
      if (!ok) return;
      bank->set_mode(0, c);
      bank->set_weight(0, 0, 1.0);
      bank->prepare();
    }
    if (edit) edit(str);
    const int row = cl.add_bank(&body);
    const int rest = cl.add_bank(&hammer);
    const int s = cl.add_string(&str, row, 0, 1.0);
    const bdsm::Term terms[2] = {{cl.bank_port(rest, 0), 1.0}, {cl.string_port(s, 0), -1.0}};
    ok = s >= 0 && cl.add_contact(terms, bdsm::ContactLaw::from_reference(100.0, 1e-3, 2.5, 0.0)) == 0 &&
         cl.prepare() == Status::ok;
    cl.set_contact_compression(0, -gap);
  }
  /// Whether the key is idle after 300 more steps, long enough for a refused certificate to be tried again.
  [[nodiscard]] bool leaves() {
    for (int i = 0; i < 300; ++i) cl.template step<false>();
    return cl.idle_keys() == 1;
  }
};

/// Mode `n` of a string made one of `hz`, lossless, its stored c_q then `c_q` times what the design gives and
/// its delta moved by `delta`.
template <class T>
std::function<void(bdsm::CBString<T>&)> one_mode(int n, double hz, double c_q, double delta,
                                                 double fs = kFs) {
  return [=](bdsm::CBString<T>& s) {
    bdsm::ModeCoeffs c;
    REQUIRE(bdsm::design_resonant_mode(hz, 0.0, 1e-3, fs, c) == Status::ok);
    c.c_q *= c_q;
    c.delta += delta;
    s.bank().set_mode(n, c);
  };
}

/// String `s` moves with no motion of its row, nor its dashpot with it: its contact hears the modes alone.
template <class T>
void deaf_to_its_row(bdsm::CBString<T>& s) {
  for (int n = 0; n < s.bank().modes(); ++n) s.bank().set_weight(s.beta_port(), n, 0.0);
  for (int i = 0; i < s.interior_ports(); ++i) s.set_psi(i, 0.0);
}

template <class T>
void gets_no_certificate() {
  using Str = bdsm::CBString<T>;
  const double nyquist = 0.5 * kFs;
  const struct {
    const char* what;
    std::function<void(Str&)> edit;
    double fs, gap;
    bool leaves;
  } cases[] = {
      {"a string as it is designed", {}, kFs, 1e-3, true},
      {"a mode at 0.45 fs", one_mode<T>(7, 0.45 * kFs, 1.0, 0.0), kFs, 1e-3, true},
      {"a mode 20 Hz below fs / 2", one_mode<T>(7, nyquist - 20.0, 1.0, 0.0), kFs, 1e-3, true},
      {"a mode near fs / 2 whose rounded coefficients are another's",  // in double, the rounding made larger
       std::is_same_v<T, float> ? one_mode<T>(7, nyquist - 1.0, 1.0, 0.0)
                                : one_mode<T>(7, nyquist - 0.05, 1.0 + 1e-9, 0.0),
       kFs, 1e-3, false},
      {"a mode whose rounding lets its energy grow sixfold", one_mode<T>(7, nyquist - 1.5812, 1.0, 0.0), kFs,
       1e-3, !std::is_same_v<T, float>},
      {"a mode 6% stiffer than its energy says", one_mode<T>(7, 2000.0, 1.06, 0.0), kFs, 1e-3, false},
      {"a mode that gains energy", one_mode<T>(7, 2000.0, 1.0, -1e-6), kFs, 1e-3, false},
      {"a string made for half the rate", {}, 0.5 * kFs, 1e-3, false},
      {"a port's weight whose square no double holds", [](Str& s) { s.bank().set_weight(0, 3, 1e-30); }, kFs,
       1e-3, true},
      {"a port so loud that the type's smallest numbers close the gap",
       [](Str& s) {
         deaf_to_its_row(s);
         s.bank().set_weight(0, 3, 1e38);
       },
       kFs, 1e-3, !std::is_same_v<T, float>},
      {"a dashpot whose force may leave the type's range, under a felt that hears no mode",
       [](Str& s) {
         for (int n = 0; n < s.bank().modes(); ++n) {
           s.bank().set_weight(0, n, 0.0);
           s.bank().set_weight(1, n, 1e-30);
         }
       },
       kFs, 1e-3, !std::is_same_v<T, float>},
      {"a gap of a tenth of a nanometer", {}, kFs, 1e-10, false},
      {"a gap of 999 m", {}, kFs, 999.0, true},
      {"a gap of infinity", {}, kFs, std::numeric_limits<double>::infinity(), false},
  };
  for (const auto& c : cases) {
    INFO(precision_name<T>() << ": " << c.what);
    RestingKey<T> key(c.edit, c.fs, c.gap);
    REQUIRE(key.ok);
    CHECK(key.leaves() == c.leaves);
  }
  {
    // Its a is 1.3e-8 with the cluster's step and -2.4e-8 with the one its kernels take in float, a rounded
    // T / 2: it gains energy at every step.
    INFO(precision_name<T>() << ": a mode 1.722 Hz below fs / 2 at 48000.61 Hz");
    constexpr double fs = 48000.61;
    RestingKey<T> key(one_mode<T>(7, 0.5 * fs - 1.722, 1.0, 0.0, fs), fs, 1e-3, fs);
    REQUIRE(key.ok);
    CHECK(key.leaves() == !std::is_same_v<T, float>);
  }
  {
    // Modes that move neither the hammer's port nor the bridge, one of them so fast that its next step or two
    // leaves the type's range: nothing but the certificate would notice.
    INFO(precision_name<T>() << ": a mode faster than a quarter of its type's range");
    const auto unheard = [](Str& s) {
      const auto small = static_cast<double>(std::numeric_limits<T>::min());
      s.set_psi(0, 0.0);
      for (int n = 0; n < s.bank().modes(); ++n) {
        s.bank().set_weight(0, n, std::is_same_v<T, float> ? small : 0.0);
        s.bank().set_weight(s.beta_port(), n, 0.0);
      }
    };
    for (const double part : {0.5, 1e-3}) {
      RestingKey<T> key(unheard);
      REQUIRE(key.ok);
      key.str.bank().set_state(2, 0.0, part * static_cast<double>(std::numeric_limits<float>::max()));
      CHECK(key.leaves() == (part < 0.1 || !std::is_same_v<T, float>));
    }
  }
  if constexpr (std::is_same_v<T, double>) {  // weights that only a double holds
    for (const int port : {0, 1}) {
      INFO("a weight of 1e-160 at port " << port);
      RestingKey<T> key([port](Str& s) { s.bank().set_weight(port, 3, 1e-160); });
      REQUIRE(key.ok);
      CHECK_FALSE(key.leaves());
      // And a weight that a mode of next to no mass makes count, whose square has one digit left.
      RestingKey<T> light([port](Str& s) {
        bdsm::ModeCoeffs c;
        REQUIRE(bdsm::design_resonant_mode(2000.0, 0.0, 1e-300, kFs, c) == Status::ok);
        s.bank().set_mode(3, c);
        for (int p = 0; p <= s.beta_port(); ++p) s.bank().set_weight(p, 3, p == port ? 2.7e-162 : 0.0);
      });
      REQUIRE(light.ok);
      CHECK_FALSE(light.leaves());
    }
  }
  // A string changed without the prepare() that asks for, until it is prepared.
  const struct {
    const char* what;
    std::function<void(Str&)> change;
  } changes[] = {
      {"the running dashpot moved to another port",
       [](Str& s) { REQUIRE(s.set_dashpot_port(2) == Status::ok); }},
      {"a port's psi", [](Str& s) { s.set_psi(0, 0.5); }},
      {"a mode's weight", [](Str& s) { s.bank().set_weight(0, 2, 1.5 * s.bank().weight(0, 2)); }},
      {"a mode's weight, the bank alone prepared",
       [](Str& s) {
         s.bank().set_weight(0, 2, 1.5 * s.bank().weight(0, 2));
         s.bank().prepare();
       }},
      {"the boundary's stiffness",
       [](Str& s) { s.set_boundary(s.boundary_mass(), 1.1 * s.boundary_stiffness()); }},
  };
  for (const auto& c : changes) {
    INFO(precision_name<T>() << ", without prepare(): " << c.what);
    RestingKey<T> key([](Str& s) {
      REQUIRE(s.prepare() == Status::ok);
      REQUIRE(s.set_dashpot(5.0) == Status::ok);
    });
    REQUIRE(key.ok);
    CHECK(key.str.prepared());
    CHECK(key.leaves());
    c.change(key.str);
    CHECK_FALSE(key.str.prepared());
    CHECK_FALSE(key.leaves());
    REQUIRE(key.cl.prepare() == Status::ok);
    CHECK(key.leaves());
  }
}

TEST_CASE("live set: what the bound does not hold for gets no certificate", "[live][refusals]") {
  gets_no_certificate<double>();
  gets_no_certificate<float>();
}

/// A key of one string and two bodies, one over the string, one before a wall, sub-stepped: on its own its
/// fast cluster may leave the second body out; held by a host it may not, since the group's idle path moves
/// the contacts' compressions itself and asks its own bound (cluster_substep.hpp).
TEST_CASE("live set: a sub-stepped group's fast cluster has no key of its own", "[live][refusals]") {
  constexpr int kSub = 2;
  bdsm::HeapArena arena(std::size_t{1} << 18);
  bdsm::ModalBank<double> board, hammer, body;
  bdsm::CBString<double> str;
  bdsm::Cluster<double> host, fast;
  bdsm::SubstepGroup<double> group;
  bdsm::StringPhysics sp;
  sp.length_m = 0.3;
  sp.max_modes = 8;
  sp.tension_n = bdsm::string_tension_for_f0(sp, 900.0);
  const double at[1] = {0.12};
  bdsm::ModeCoeffs c;
  REQUIRE(str.init(arena, 8, 1, kSub * kFs) == Status::ok);
  REQUIRE(bdsm::configure_cb_string(str, sp, at) == Status::ok);
  for (auto [bank, kg, fs] : {std::tuple<bdsm::ModalBank<double>*, double, double>{&board, 0.5, kFs},
                              {&hammer, 0.005, kSub * kFs},
                              {&body, 0.005, kSub * kFs}}) {
    REQUIRE(bank->init(arena, 1, 1, fs) == Status::ok);
    REQUIRE(bdsm::design_rigid_body(kg, fs, c) == Status::ok);
    bank->set_mode(0, c);
    bank->set_weight(0, 0, 1.0);
    bank->prepare();
  }
  REQUIRE(fast.init(arena, {.banks = 2, .strings = 1, .ports = 3, .contacts = 2, .terms = 3}, kSub * kFs) ==
          Status::ok);
  const int h = fast.add_bank(&hammer);
  const int b = fast.add_bank(&body);
  const int s = fast.add_string(&str);
  const bdsm::Term on_string[2] = {{fast.bank_port(h, 0), 1.0}, {fast.string_port(s, 0), -1.0}};
  const bdsm::Term on_wall[1] = {{fast.bank_port(b, 0), 1.0}};
  REQUIRE(fast.add_contact(on_string, bdsm::ContactLaw::from_reference(100.0, 1e-3, 2.5, 0.0)) == 0);
  REQUIRE(fast.add_contact(on_wall, bdsm::ContactLaw::from_reference(1e6, 1e-3, 1.0, 0.0)) == 1);
  REQUIRE(fast.prepare() == Status::ok);
  CHECK(fast.live_set_keys() == 1);  // the body before the wall, on its own
  REQUIRE(group.init(arena, &fast, kSub, str.bank().modes()) == Status::ok);
  REQUIRE(host.init(arena,
                    {.banks = 1, .strings = 1, .ports = 1, .terms = 1, .host_ports = 1, .substep_groups = 1},
                    kFs) == Status::ok);
  REQUIRE(host.add_bank(&board) == 0);
  REQUIRE(host.add_substep_group(&group) == 0);
  REQUIRE(host.add_substep_string(0, s, 0, 0, 1.0) == 0);
  REQUIRE(host.prepare() == Status::ok);
  REQUIRE(group.holder() == &host);
  CHECK(fast.live_set_keys() == 0);
}

/// Creeps, in a thread that takes and drops flush-to-zero every 100 steps: a hammer whose speed is subnormal
/// is stopped by the first step under flush-to-zero; one whose speed is not, but moves its coordinate by a
/// subnormal, stands still under flush-to-zero while the coordinate is zero, and creeps under IEEE
/// arithmetic. The same bits, whichever mode it came to rest in; and out of the step where it stands still in
/// the first hundred steps, which are under flush-to-zero.
template <class T>
void creeps(std::initializer_list<double> speeds, std::initializer_list<double> places) {
  for (const double v : speeds)
    for (const double q : places) {
      INFO(precision_name<T>() << ": hammer speed " << v << " at " << q);
      RestingKey<T> off;
      RestingKey<T> on;
      REQUIRE(off.ok);
      REQUIRE(on.ok);
      off.cl.set_live_set(bdsm::Cluster<T>::LiveSet::off);
      const auto same = [&] {
        off.cl.template step<false>();
        on.cl.template step<false>();
        const auto bits = [](double x) { return std::bit_cast<std::uint64_t>(x); };
        return bits(off.hammer.velocity(0)) == bits(on.hammer.velocity(0)) &&
               bits(off.hammer.position(0)) == bits(on.hammer.position(0)) &&
               bits(off.hammer.flow_end(0)) == bits(on.hammer.flow_end(0)) &&
               bits(off.cl.contact_state(0).rate) == bits(on.cl.contact_state(0).rate) &&
               bits(off.cl.contact_state(0).compression) == bits(on.cl.contact_state(0).compression);
      };
      off.hammer.set_state(0, q, v);
      on.hammer.set_state(0, q, v);
      const bool stands = q != 0.0 || std::fabs(v) / kFs < static_cast<double>(std::numeric_limits<T>::min());
      int wrong = 0;
      bool first = true;
      for (const bool flush : {true, false, true, false, true}) {
        flush_to_zero(flush);
        for (int i = 0; i < 100; ++i) wrong += same() ? 0 : 1;
        if (first && stands) CHECK(on.cl.idle_keys() == 1);
        first = false;
      }
      flush_to_zero(false);
      CHECK(wrong == 0);
    }
}
TEST_CASE("live set: a creep that flush-to-zero stops", "[live][random][modes]") {
  creeps<double>({1e-310, -5e-324, 1e-305, 3e-304, 1e-300}, {0.0, 1e-3});
  creeps<float>({1e-41, -1.5e-45, 5e-38, 3e-34}, {0.0, 1e-3});
}
/// What a thread that flushes subnormals compares as zero is not one: a known effort of 1e-310 N on a resting
/// hammer, which the hammer's bank records, and a last force of about 1e-310 N, which a contact's force
/// history keeps for two steps more.
TEST_CASE("live set: what a flushing thread takes for zero is not one", "[live][modes]") {
  using A = ClusterTestAccess;
  const auto bits = [](double x) { return std::bit_cast<std::uint64_t>(x); };
  for (const bool effort : {true, false}) {
    INFO((effort ? "an effort" : "a last force"));
    RestingKey<double> off;
    RestingKey<double> on;
    REQUIRE((off.ok && on.ok));
    off.cl.set_live_set(bdsm::Cluster<double>::LiveSet::off);
    int wrong = 0;
    const auto step = [&] {
      off.cl.step<false>();
      on.cl.step<false>();
      const bdsm::ContactState& a = off.cl.contact_state(0);
      const bdsm::ContactState& b = on.cl.contact_state(0);
      const bool same = bits(off.hammer.external_effort(0)) == bits(on.hammer.external_effort(0)) &&
                        bits(A::contact_F_prev(off.cl, 0)) == bits(A::contact_F_prev(on.cl, 0)) &&
                        bits(A::contact_F_prev2(off.cl, 0)) == bits(A::contact_F_prev2(on.cl, 0)) &&
                        bits(a.force) == bits(b.force) && bits(a.warm_start) == bits(b.warm_start) &&
                        bits(a.compression) == bits(b.compression);
      wrong += same ? 0 : 1;
    };
    double force = 0.0;
    if (effort) {
      flush_to_zero(true);
      for (int i = 0; i < 10; ++i) step();
      CHECK(on.cl.idle_keys() == 1);
      flush_to_zero(false);  // the caller's thread, between two blocks
      for (RestingKey<double>* k : {&off, &on}) k->cl.external_bank_effort(1, 0, 1e-310);
    } else {
      // The felt touches for one step, from 10 um deep to a millimeter away: enough room for a certificate.
      for (RestingKey<double>* k : {&off, &on}) {
        REQUIRE(k->cl.set_contact_law(0, bdsm::ContactLaw::from_reference(3e-303, 1e-3, 2.5, 0.0)) ==
                Status::ok);
        k->cl.set_contact_compression(0, 1e-5);
        k->hammer.set_state(0, 0.0, -48.0);
      }
      step();
      force = off.cl.contact_state(0).force;
      for (RestingKey<double>* k : {&off, &on}) k->hammer.set_state(0, 0.0, 0.0);
    }
    CHECK((effort || (force > 0.0 && force < std::numeric_limits<double>::min())));
    flush_to_zero(true);
    for (int i = 0; i < 20; ++i) step();
    flush_to_zero(false);
    CHECK(wrong == 0);
    CHECK(on.cl.idle_keys() == 1);
  }
}
TEST_CASE("live set: the floating-point mode may change between two steps", "[live][random][modes]") {
  const Coverage cov =
      random_hammers<double>(30, 3000, bdsm::Cluster<double>::LiveSet::on, nullptr, Run::modes);
  if (std::getenv("BDSM_LIVE_SCENES") == nullptr) CHECK(cov.left > 200);
  (void)random_hammers<float>(30, 3000, bdsm::Cluster<float>::LiveSet::on, nullptr, Run::modes);
}

TEST_CASE("live set: the certificate bounds a string's motion", "[live][bound]") {
  bound_holds<double>(400, 4000);
  bound_holds<float>(100, 4000);
}

TEST_CASE("live set: the T21 library, on against off, double", "[live][library]") {
  library_on_off<double>();
}
TEST_CASE("live set: the T21 library, on against off, float", "[live][library]") { library_on_off<float>(); }

TEST_CASE("live set: random scenes, on against off, double", "[live][random]") {
  const Coverage cov = random_hammers<double>(90, 3000, bdsm::Cluster<double>::LiveSet::on);
  if (std::getenv("BDSM_LIVE_SCENES") != nullptr) return;
  // Every way out of the set and back was taken, and every kind of change fell on an idle key's parts.
  CHECK(cov.left > 700);
  CHECK(cov.returned > 500);
  CHECK(cov.renewed > 700);
  CHECK(cov.joined > 80);
  CHECK(cov.joined_pressed > 30);
  CHECK(cov.rest_pressed > 10000);
  CHECK(cov.beside > 10000);
  CHECK(cov.failed_beside > 40);
  CHECK(cov.ineligible > 10);
  // The sub-stepped keys were quiet, with their hammers at rest and in flight, and came out of it.
  CHECK(cov.quiet_left > 400);
  CHECK(cov.quiet_ended > 400);
  CHECK(cov.quiet_flying > 10000);
  CHECK(cov.runs > 20000);
  for (int k = 0; k < kChanges; ++k) {
    INFO(kChangeNames[k]);
    CHECK(cov.on_idle[static_cast<std::size_t>(k)] > 0);
  }
}
TEST_CASE("live set: random scenes, on against off, float", "[live][random]") {
  (void)random_hammers<float>(60, 3000, bdsm::Cluster<float>::LiveSet::on);
}
TEST_CASE("live set: random scenes, its bound beside the full solve", "[live][random][shadow]") {
  const Coverage cov = random_hammers<double>(60, 3000, bdsm::Cluster<double>::LiveSet::shadow);
  CHECK(cov.full_pressed == 0);
}
TEST_CASE("live set: random scenes, the job path on against the serial step off",
          "[live][random][job][tsan]") {
  bdsm::t21::CandidateSpec spec;
  spec.policy = bdsm::t21::Policy::park;
  spec.participants = 3;
  (void)random_hammers<double>(40, 2000, bdsm::Cluster<double>::LiveSet::on, &spec);
}

TEST_CASE("live set: a layout string's marks tell every change since its last step", "[live][layout]") {
  marks_tell_changes<double>();
  marks_tell_changes<float>();
}

TEST_CASE("live set: a resting contact closed within one step is foreseen", "[live][kick][M25b][M25c]") {
  kicks_foreseen<double>(300);
  kicks_foreseen<float>(100);
}

/// The scenes that two of the live set's mutants must fail (scripts/mutants: M25a and M26; the other two fail
/// the kicks above; each binary is this file against its patched header). On the real headers they pass.
TEST_CASE("live set: the scenes its mutants must fail", "[live][random][M25a][M26]") {
  (void)random_hammers<double>(30, 3000, bdsm::Cluster<double>::LiveSet::on);
}

/// A certificate is good for 2^15 steps at most (its margin allows for that much rounding), and is renewed at
/// half its age: at rest for longer, a key stays out.
TEST_CASE("live set: a rest longer than a certificate lasts", "[live][random][rest]") {
  const Coverage cov = random_hammers<double>(kSanitized ? 1 : 4, 80000, bdsm::Cluster<double>::LiveSet::on,
                                              nullptr, Run::rest);
  CHECK(cov.renewed > 0);
}

}  // namespace
