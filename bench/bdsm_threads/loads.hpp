#pragma once
// -- Bench / bdsm_threads: what the participants run --------------------------------------------------------
// OBJECT:    the runner's loads: a scene of T21's library (tests/cpp/t21/scenes.hpp) stepped in jobs of one
//            control period, as an engine's block steps it, with the notes and the pedal of its schedule and
//            the work after each sample in the job's hooks; and a job of two clusters, a wired key beside a
//            string key that one participant steps whole. make_load() builds one by name.
// INVARIANT: a load runs its scene's own code: the same cluster, assembly and hooks' work as T21's candidates
//            step, so its bits are the serial step's (T21 shows that; nothing is compared here); every job
//            is 32 samples from a control tick; the schedule repeats for as long as the run lasts, its events
//            at the ticks they fall in; a refused job ends the run (job() returns false).
// ENFORCED:  test: ctest's bdsm_threads_smoke steps a load of each kind; review.
// SEE:       main.cpp (which loads each measurement runs); t21/scene.hpp (a scene's seams for the job path);
//            t21/candidates.hpp (JobStepper, which holds the same jobs against the serial step);
//            bdsm/junctions/{cluster_job.hpp, multi_cluster_job.hpp}; ADR-0003 3.1 (the scenes).
//
// The strings' order. A host row is one unit of the job, and its strings are cheap to run together only where
// they stand together in the layout. A5's builder is to put them so ("strings ordered by row", ADR-0003 9.1),
// and T21's scenes named "rows" do; the others keep the older order, key by key, in which every string is a
// piece of its own and a sample takes about a third longer at one participant. So the numbers that say what
// the job path costs a piano are the "rows" loads'.
//
// Only what a player does is kept of a schedule: strikes, dampers and the pedal. T21's scenes also throw
// external efforts, impedance changes and retunes at random samples, to try the job path's corners; those
// would add their own cost to the numbers. "<scene>:idle" keeps nothing: every string sounding, no hammer
// thrown.
//
// And only what a plug-in asks of an assembly: its samples. T21's scenes also hand it telemetry, for which a
// BridgeKey sums the stored energy of its cluster and its output tail at every sample; for one key that is
// most of the time it takes.
//
// What a job held (JobKind) is read around it: a job of the chord's contacts costs several times one between
// two strikes, and an average over both says little about either.

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "bdsm/config.hpp"
#include "bdsm/junctions/cluster.hpp"
#include "bdsm/junctions/multi_cluster_job.hpp"
#include "bdsm/junctions/substep.hpp"
#include "bdsm/pools/escape.hpp"
#include "bdsm/pools/timed_spin.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/rt/executor.hpp"

#include "bdsm_threads/phases.hpp"
#include "t21/scene.hpp"
#include "t21/scenes.hpp"

namespace bdsmbench {

/// The wait policy of a run's jobs: the real-time pool's (TimedSpin), or the same with every unit and wait
/// timed (PhaseProbe, phases.hpp).
enum class Watch : std::uint8_t { plain, probed };

/// What a job of 32 samples held.
enum class JobKind : std::uint8_t {
  steady,   ///< no contact at either end, and no key struck: the strings alone
  strike,   ///< a key was struck at its first sample
  contact,  ///< a hammer pushed a string before its first sample and after its last: the jobs behind a
            ///< strike's, each cheaper than the one before as the hammers leave their strings
  edge,     ///< a contact began or ended in it
};
inline constexpr int kJobKinds = 4;
[[nodiscard]] constexpr const char* job_kind_name(JobKind k) noexcept {
  constexpr const char* names[kJobKinds] = {"steady", "strike", "contact", "edge"};
  return names[static_cast<int>(k)];
}

/// A load: what every participant of a run works on. One thread at a time calls it: the tool's between runs
/// (bind), the run's caller within one (the rest).
class Load {
 public:
  Load() = default;
  Load(const Load&) = delete;
  Load& operator=(const Load&) = delete;
  virtual ~Load() = default;
  /// Every job from now on on `executor`, under `watch`'s policy; null: the serial step, no job. The executor
  /// before is quiesced and let go. False where the binding was refused. Off the audio thread.
  [[nodiscard]] virtual bool bind(bdsm::rt::Executor* executor, Watch watch = Watch::plain) = 0;
  /// The schedule's events that fall in the next 32 samples, applied; whether a key was struck.
  virtual bool events() = 0;
  /// The next 32 samples: one job of `participants`, or serially while nothing is bound. False: refused.
  [[nodiscard]] virtual bool job(int participants) = 0;
  /// The contacts that pushed a string at the last sample.
  [[nodiscard]] virtual int live() const = 0;
};

namespace load_detail {

/// The events of `scene` a load keeps, in order (the file comment).
template <class T>
[[nodiscard]] std::vector<bdsm::t21::Event> played(const bdsm::t21::Scene<T>& scene) {
  std::vector<bdsm::t21::Event> out;
  for (const bdsm::t21::Event& e : scene.events())
    if (e.kind == bdsm::t21::EventKind::strike || e.kind == bdsm::t21::EventKind::damper ||
        e.kind == bdsm::t21::EventKind::damper_lift || e.kind == bdsm::t21::EventKind::pedal)
      out.push_back(e);
  return out;
}

/// The contacts of host cluster c that pushed a string at its last sample, its sub-stepped groups' included
/// (a group's: in contact in one of the sample's sub-steps), as T21's census counts them.
template <class T>
[[nodiscard]] int live_contacts(const bdsm::Cluster<T>& c) noexcept {
  int n = 0;
  for (int k = 0; k < c.contacts(); ++k) n += c.contact_state(k).force > 0.0 ? 1 : 0;
  for (int g = 0; g < c.substep_groups(); ++g) {
    const bdsm::SubstepGroup<T>& group = c.substep_group(g);
    const int nc = group.fast() != nullptr ? group.fast()->contacts() : 0;
    for (int k = 0; k < nc && k < bdsm::SubstepGroup<T>::kMaxContacts; ++k)
      n += group.contact_substeps(k) > 0 ? 1 : 0;
  }
  return n;
}

/// A scene, its schedule repeated, and its clusters' contacts.
template <class T>
class Played {
 public:
  Played(std::unique_ptr<bdsm::t21::Scene<T>> scene, bool with_events) : scene_(std::move(scene)) {
    if (with_events) events_ = played(*scene_);
    const bdsm::t21::Parts<T>& p = scene_->parts();
    const auto add = [this](const bdsm::Cluster<T>* c) {
      if (c != nullptr && !c->owned_by_host()) hosts_.push_back(c);
    };
    for (const bdsm::Cluster<T>* c : p.clusters) add(c);
    for (const bdsm::KeyChord<T>* c : p.chords) add(&c->cluster());
    for (const bdsm::BridgeKey<T>* k : p.bridge_keys) add(&k->cluster());
    for (const bdsm::StringKey<T>* k : p.string_keys) add(&k->cluster());
  }
  [[nodiscard]] bdsm::t21::Scene<T>& scene() noexcept { return *scene_; }
  /// Load::events for this scene: the schedule's next 32 samples, which begin again at its end.
  bool events() {
    bool struck = false;
    at_ += bdsm::kControlPeriod;
    for (; next_ < events_.size() && events_[next_].sample < at_; ++next_) {
      const bool took = scene_->apply(events_[next_]);
      struck = struck || (took && events_[next_].kind == bdsm::t21::EventKind::strike);
    }
    if (at_ >= scene_->samples()) {
      at_ = 0;
      next_ = 0;
    }
    return struck;
  }
  /// Its live contacts (Load::live).
  [[nodiscard]] int live() const noexcept {
    int n = 0;
    for (const bdsm::Cluster<T>* c : hosts_) n += live_contacts(*c);
    return n;
  }

 private:
  std::unique_ptr<bdsm::t21::Scene<T>> scene_;
  std::vector<const bdsm::Cluster<T>*> hosts_;  ///< its clusters, but the fast ones a group owns
  std::vector<bdsm::t21::Event> events_;        ///< the schedule kept
  std::size_t next_ = 0;                        ///< its next event
  std::int64_t at_ = 0;                         ///< the samples of the schedule begun
};

/// The hooks of a cluster scene's job: the scene's work after each sample (the catch; the FDN and the mics).
template <class T>
struct AfterStep {
  bdsm::t21::Scene<T>* scene = nullptr;  ///< whose after_step runs

  template <bool Audit>
  void at_sample_begin(int /*s*/) noexcept BDSM_NONBLOCKING {}
  // after_step is virtual and unannotated: the pools' escape for this body, as T21's own hooks have.
  BDSM_POOLS_ESCAPE_BEGIN
  template <bool Audit>
  void after_tail(int /*s*/) noexcept BDSM_NONBLOCKING {
    scene->after_step(Audit);
  }
  BDSM_POOLS_ESCAPE_END
  template <bool Audit>
  void at_sample_end(int /*s*/) noexcept BDSM_NONBLOCKING {}
};

/// A string key stepped whole by one participant of a job of several clusters (bdsm::WholeJobUnit).
template <class T>
struct WholeKey {
  bdsm::StringKey<T>* key = nullptr;  ///< the key
  bdsm::t21::CallBuffers buffers;     ///< where the job's samples go

  template <bool Audit>
  void run(int samples) noexcept BDSM_NONBLOCKING {
    key->template process<Audit>(buffers.out0, samples);
  }
  template <bool Audit>
  void after_job(int /*samples*/) noexcept BDSM_NONBLOCKING {}
};

/// `samples` samples of an assembly scene's process(), its buffers the scene's and no telemetry; false where
/// a job of it was refused.
template <class T>
[[nodiscard]] bool process(bdsm::t21::Scene<T>& scene, int samples) {
  const bdsm::t21::AssemblyRef<T> a = scene.assembly();
  const bdsm::t21::CallBuffers b = scene.begin_call();
  if (a.bridge_key != nullptr) {
    a.bridge_key->process(b.out0, b.out1, samples);
    return !a.bridge_key->executor_bound() || a.bridge_key->last_job_status() == bdsm::Status::ok;
  }
  if (a.chord != nullptr) {
    a.chord->process(b.out0, samples);
    return !a.chord->executor_bound() || a.chord->last_job_status() == bdsm::Status::ok;
  }
  a.string_key->process(b.out0, samples);
  return !a.string_key->executor_bound() || a.string_key->last_job_status() == bdsm::Status::ok;
}

}  // namespace load_detail

// ===========================================================================================================
// The loads
// ===========================================================================================================

/// One scene of the library, its cluster's or its assembly's jobs.
template <class T>
class SceneLoad final : public Load {
 public:
  SceneLoad(std::unique_ptr<bdsm::t21::Scene<T>> scene, bool with_events)
      : played_(std::move(scene), with_events),
        cluster_(played_.scene().stepped_cluster()),
        assembly_(played_.scene().assembly()) {
    hooks_.scene = &played_.scene();
  }
  ~SceneLoad() override { (void)bind(nullptr, Watch::plain); }

  [[nodiscard]] bool bind(bdsm::rt::Executor* ex, Watch watch) override {
    return watch == Watch::probed ? bind_as<PhaseProbe>(ex) : bind_as<bdsm::pools::TimedSpin>(ex);
  }
  bool events() override { return played_.events(); }
  [[nodiscard]] bool job(int participants) override {
    if (cluster_ == nullptr) return load_detail::process(played_.scene(), bdsm::kControlPeriod);
    if (bound_)
      return cluster_->template run_job<false>(bdsm::kControlPeriod, participants) == bdsm::Status::ok;
    for (int i = 0; i < bdsm::kControlPeriod; ++i) played_.scene().step(false);
    return true;
  }
  [[nodiscard]] int live() const override { return played_.live(); }
  /// The scene stepped.
  [[nodiscard]] bdsm::t21::Scene<T>& scene() noexcept { return played_.scene(); }

 private:
  /// bind() under policy Wait.
  template <class Wait>
  bool bind_as(bdsm::rt::Executor* ex) {
    if (cluster_ != nullptr)
      return bind_to(ex, *cluster_, [&] { return cluster_->template bind_executor<Wait>(*ex, &hooks_); });
    if (assembly_.bridge_key != nullptr)
      return bind_to(ex, *assembly_.bridge_key,
                     [&] { return assembly_.bridge_key->template bind_executor<Wait>(*ex); });
    if (assembly_.chord != nullptr)
      return bind_to(ex, *assembly_.chord,
                     [&] { return assembly_.chord->template bind_executor<Wait>(*ex); });
    return bind_to(ex, *assembly_.string_key,
                   [&] { return assembly_.string_key->template bind_executor<Wait>(*ex); });
  }
  /// bind() for `part`, the cluster or the assembly: unbound, then bound by `bind` where there is an
  /// executor.
  template <class Part, class Bind>
  bool bind_to(bdsm::rt::Executor* ex, Part& part, Bind&& bind) {
    part.unbind_executor();
    bound_ = false;
    if (ex == nullptr) return true;
    bound_ = bind() == bdsm::Status::ok;
    return bound_;
  }

  load_detail::Played<T> played_;
  bdsm::Cluster<T>* cluster_;           ///< a cluster scene's, or null
  bdsm::t21::AssemblyRef<T> assembly_;  ///< an assembly scene's, or none
  load_detail::AfterStep<T> hooks_;     ///< a cluster scene's
  bool bound_ = false;                  ///< an executor is bound
};

/// Two clusters in one job (ADR-0003 5.2's amendment): a wired key, participant 0's, its FDN and mics in the
/// trailing unit, beside a sub-stepped string key on a board of its own that one participant steps whole. The
/// pair of T21's joint scene key_beside_key.
template <class T>
class PairLoad final : public Load {
 public:
  PairLoad(std::unique_ptr<bdsm::t21::Scene<T>> wired, std::unique_ptr<bdsm::t21::Scene<T>> string)
      : wired_(std::move(wired), true), string_(std::move(string), true) {
    bdsm::BridgeKey<T>* const main = wired_.scene().assembly().bridge_key;
    unit_.key = string_.scene().assembly().string_key;
    if (main == nullptr || unit_.key == nullptr) return;
    typename bdsm::MultiClusterJob<T>::Capacity cap;
    cap.max_participants = bdsm::t21::kSceneParticipants;
    cap.whole = 1;
    cap.objects = bdsm::BridgeKey<T>::kJobObjects;
    cap.add(main->cluster().capacity());
    arena_ = std::make_unique<bdsm::HeapArena>(bdsm::MultiClusterJob<T>::required_bytes(cap));
    ready_ = job_.init(*arena_, cap) == bdsm::Status::ok && main->join(job_) >= 0 &&
             unit_.key->join_whole(job_, &unit_) && job_.prepare() == bdsm::Status::ok;
  }
  ~PairLoad() override { job_.dissolve(); }
  /// Both scenes are there and the job took them.
  [[nodiscard]] bool ready() const noexcept { return ready_; }

  [[nodiscard]] bool bind(bdsm::rt::Executor* ex, Watch watch) override {
    job_.unbind_executor();
    bound_ = false;
    if (ex == nullptr) return true;
    bound_ = (watch == Watch::probed
                  ? job_.template bind_executor<PhaseProbe>(*ex)
                  : job_.template bind_executor<bdsm::pools::TimedSpin>(*ex)) == bdsm::Status::ok;
    return bound_;
  }
  bool events() override {
    const bool a = wired_.events();
    const bool b = string_.events();
    return a || b;
  }
  [[nodiscard]] bool job(int participants) override {
    if (!bound_)
      return load_detail::process(wired_.scene(), bdsm::kControlPeriod) &&
             load_detail::process(string_.scene(), bdsm::kControlPeriod);
    const bdsm::t21::CallBuffers b = wired_.scene().begin_call();
    wired_.scene().assembly().bridge_key->open_job(b.out0, b.out1);
    unit_.buffers = string_.scene().begin_call();
    return job_.template run_job<false>(bdsm::kControlPeriod, participants) == bdsm::Status::ok;
  }
  [[nodiscard]] int live() const override { return wired_.live() + string_.live(); }

 private:
  load_detail::Played<T> wired_;
  load_detail::Played<T> string_;
  load_detail::WholeKey<T> unit_;
  std::unique_ptr<bdsm::HeapArena> arena_;  ///< the job's records and plan
  bdsm::MultiClusterJob<T> job_;            ///< after the keys: it lets them go before they go
  bool ready_ = false;
  bool bound_ = false;
};

/// Scene `name` at its full length: one of the library's, or one of four that only this runner needs, made by
/// the library's builders: the piano with 8 and with 88 hammers and the wired strings with their board split,
/// each with its strings in host-row order, and the chord of eight keys between the library's two. Null for
/// no scene's name, or one that did not build.
template <class T>
[[nodiscard]] std::unique_ptr<bdsm::t21::Scene<T>> make_scene(std::string_view name) {
  using bdsm::t21::ProxyVariant;
  constexpr std::uint64_t kSeed = 1;
  constexpr auto kFull = bdsm::t21::Length::full;
  if (name == "proxy_8_rows")
    return bdsm::t21::ProxyScene<T>::build(ProxyVariant::keys8_detuned, "proxy_8_rows", kFull, kSeed, true);
  if (name == "proxy_88_rows")
    return bdsm::t21::ProxyScene<T>::build(ProxyVariant::chord88, "proxy_88_rows", kFull, kSeed, true);
  if (name == "wired_rows_ranges")
    return bdsm::t21::WiredScene<T>::build(true, "wired_rows_ranges", kFull, kSeed,
                                           bdsm::t21::BoardSplit{4, 4});
  if (name == "top_chord_ff_8") return bdsm::t21::ChordScene<T>::template top<8>(kFull, kSeed);
  for (const bdsm::t21::SceneEntry<T>& e : bdsm::t21::library<T>())
    if (name == e.name) return e.build(kFull, kSeed);
  return nullptr;
}

/// The load `name`: "key_beside_key" (PairLoad), or a scene, "<scene>:idle" without its events. Null for no
/// load's name, or one that did not build.
template <class T>
[[nodiscard]] std::unique_ptr<Load> make_load(std::string_view name) {
  if (name == "key_beside_key") {
    auto wired = make_scene<T>("wired_key");
    auto string = make_scene<T>("damped_key_60_k4");
    if (wired == nullptr || string == nullptr) return nullptr;
    auto pair = std::make_unique<PairLoad<T>>(std::move(wired), std::move(string));
    return pair->ready() ? std::move(pair) : nullptr;
  }
  constexpr std::string_view kIdle = ":idle";
  const bool idle = name.ends_with(kIdle);
  if (idle) name.remove_suffix(kIdle.size());
  auto scene = make_scene<T>(name);
  if (scene == nullptr) return nullptr;
  return std::make_unique<SceneLoad<T>>(std::move(scene), !idle);
}

}  // namespace bdsmbench
