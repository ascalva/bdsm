#pragma once
// -- Bench / bdsm_threads: what the participants run --------------------------------------------------------
// OBJECT:    the runner's loads: a scene of T21's library (tests/cpp/t21/scenes.hpp) stepped in jobs of one
//            control period, as an engine's block steps it, with the notes and the pedal of its schedule and
//            the work after each sample in the job's hooks; a job of two clusters, a wired key beside a
//            string key that one participant steps whole; and the piano itself, all 88 keys, played by MIDI.
//            make_load() builds one by name.
// INVARIANT: a load runs its scene's own code: the same cluster, assembly and hooks' work as T21's candidates
//            step, so its bits are the serial step's (T21 shows that, and test_piano_jobs.cpp for the piano;
//            nothing is compared here); job() steps the 32 samples behind a control tick, as one job of the
//            cluster, or as several where a performance from a file has a message between two ticks; the
//            schedule repeats for as long as the run lasts, a scene's events moved to the tick before them; a
//            refused job ends the run (job() returns false).
// ENFORCED:  test: ctest's bdsm_threads_smoke steps a load of each kind; review.
// SEE:       main.cpp (which loads each measurement runs); t21/scene.hpp (a scene's seams for the job path);
//            t21/candidates.hpp (JobStepper, which holds the same jobs against the serial step);
//            bdsm/assemblies/piano.hpp (the piano's job path); bdsm/junctions/{cluster_job.hpp,
//            multi_cluster_job.hpp}; ADR-0003 3.1 (the scenes).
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
//
// The piano. The scenes stand for parts of it, made before it was: their keys all step at the host rate, or
// they are a few keys alone. PianoLoad steps the real one, through the process() that a plug-in will call,
// its MIDI in the call; kPianoPlays says what is played, two of them the performances of the performance test
// T19. Every run begins with the piano at rest and the same notes, and the crew's warm-up blocks
// (Crew::kWarmBlocks, 53 ms) take the first ones, so that a run of a ringing piano times no strike. Its
// strings, felts and hammers are those of the default piano at 48 kHz.

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "bdsm/assemblies/assembly_process.hpp"
#include "bdsm/assemblies/piano.hpp"
#include "bdsm/assemblies/piano_spec.hpp"
#include "bdsm/config.hpp"
#include "bdsm/control/midi.hpp"
#include "bdsm/junctions/cluster.hpp"
#include "bdsm/junctions/multi_cluster_job.hpp"
#include "bdsm/junctions/substep.hpp"
#include "bdsm/pools/escape.hpp"
#include "bdsm/pools/timed_spin.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/rt/executor.hpp"

#include "bdsm_threads/midi_file.hpp"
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
  strike,   ///< a key was struck in it: at its first sample, but in a performance from a file at any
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
  /// The schedule's events that fall in the next 32 samples, applied, or given to job() to apply (the
  /// piano's: MIDI goes in with the samples); whether a key was struck.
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

// -- The whole piano ----------------------------------------------------------------------------------------

/// What a PianoLoad plays, by name. Every run starts at rest, sample 0. Either notes struck together, 32
/// samples in, or a performance from a file.
struct PianoPlay {
  std::string_view name;       ///< behind "piano:", "piano_whole:" and "piano_blocks:"; "live"'s
  std::span<const int> notes;  ///< struck together
  int velocity = 0;            ///< their velocity
  int every = 0;               ///< struck again after so many samples; 0: once
  bool pedal = true;           ///< the sustain pedal goes down at sample 0: every string is free to ring
  /// Then it moves up and down about its bite, so that every damper that no played key holds up (61 of the
  /// 69) moves at every tick.
  bool flutter = false;
  const char* file = nullptr;  ///< the performance's file name (PianoFiles), or null
};
/// BM_Piano's chord, two hands from C2 to E5: C2 G2 E3 G3 C4 G4 C5 E5. The two G run in sub-steps, the others
/// at the host rate (substep_count at 48 kHz, the table of 2026-12-24).
inline constexpr std::array<int, 8> kEightNotes{36, 43, 52, 55, 60, 67, 72, 76};
/// Every key.
inline constexpr std::array<int, bdsm::PianoSpec::kKeys> kEveryNote = [] {
  std::array<int, bdsm::PianoSpec::kKeys> all{};
  for (std::size_t k = 0; k < all.size(); ++k) all[k] = bdsm::PianoSpec::kLowestNote + static_cast<int>(k);
  return all;
}();
/// All ten fingers, two hands from G1 to G5.
inline constexpr std::array<int, 10> kTenNotes{31, 38, 43, 47, 50, 62, 67, 71, 74, 79};
/// A tenth of a second.
inline constexpr int kStrikeAgain = 4800;
/// The plays: nothing; eight keys ringing, struck once, in the warm-up; the loud chord, on strings that still
/// ring from the last one; ten loud notes with the other keys' dampers on their strings; those eight keys
/// under a pedal that never rests; the eight keys held and the loud chord again, both without the pedal, when
/// the dampers lie on all other strings; every key at once, which no pianist does, for the most a step can
/// hold; and T19's two performances (ADR-0002 9.6: eight notes a second with the pedal; twenty a second,
/// loud, and ten-note chords).
inline constexpr PianoPlay kPianoPlays[] = {
    {.name = "rest", .notes = {}, .pedal = false},
    {.name = "ring", .notes = kEightNotes, .velocity = 100},
    {.name = "chord", .notes = kEightNotes, .velocity = 127, .every = kStrikeAgain},
    {.name = "ten", .notes = kTenNotes, .velocity = 120, .every = kStrikeAgain, .pedal = false},
    {.name = "pedal", .notes = kEightNotes, .velocity = 100, .flutter = true},
    {.name = "held", .notes = kEightNotes, .velocity = 100, .pedal = false},
    {.name = "dry", .notes = kEightNotes, .velocity = 127, .every = kStrikeAgain, .pedal = false},
    {.name = "all", .notes = kEveryNote, .velocity = 127, .every = kStrikeAgain},
    {.name = "typical", .notes = {}, .pedal = false, .file = "t19_typical.mid"},
    {.name = "dense", .notes = {}, .pedal = false, .file = "t19_dense.mid"},
};
/// Where the performances' files are (the runner's --midi). Set before the first load is made.
struct PianoFiles {
  static inline std::string folder;  ///< "" for none: the plays from a file do not build
};

/// The messages of a play, 32 samples after 32 samples.
class PianoMessages {
 public:
  static constexpr double kFs = 48000.0;  ///< the plays' sample rate

  /// Those of `play`, from its first sample on.
  explicit PianoMessages(const PianoPlay& play) : play_(play) {
    if (play.file != nullptr) file_ = read_midi_file(PianoFiles::folder + "/" + play.file, kFs);
  }
  /// A performance from a file was read.
  [[nodiscard]] bool ready() const noexcept { return play_.file == nullptr || !file_.empty(); }
  /// From the first sample again.
  void restart() noexcept { at_ = 0, next_ = 0; }
  /// The next 32 samples' (messages(), count()); whether a key is struck in them. On the audio thread.
  bool next() noexcept {
    count_ = 0;
    const bool struck = play_.file != nullptr ? next_of_file() : next_of_notes();
    at_ += bdsm::kControlPeriod;
    return struck;
  }
  [[nodiscard]] const bdsm::TimedMidi* messages() const noexcept { return messages_.data(); }
  [[nodiscard]] int count() const noexcept { return count_; }

 private:
  /// How long the fluttering pedal goes one way [samples]: the 10 ms its position lags a message by
  /// (PedalSpec::smoothing_s). Between the values 46 and 81 it then swings from 0.44 to 0.56 of its travel,
  /// the middle of the dampers' rise (LiftCurve), and reaches neither end of it.
  static constexpr int kFlutter = 480;
  static_assert(kFlutter % bdsm::kControlPeriod == 0 && kStrikeAgain % bdsm::kControlPeriod == 0);

  /// The messages of the next 32 samples: of a chord struck again and again, and of its pedal.
  bool next_of_notes() noexcept {
    if (play_.pedal && at_ == 0) add(0, 0xB0, 64, 127);
    if (play_.flutter && at_ > 0 && at_ % kFlutter == 0) add(0, 0xB0, 64, at_ / kFlutter % 2 == 0 ? 81 : 46);
    const std::int64_t since = at_ - bdsm::kControlPeriod;  // the notes, a job after the pedal
    const bool strike =
        !play_.notes.empty() && (since == 0 || (play_.every > 0 && since > 0 && since % play_.every == 0));
    if (strike)
      for (const int note : play_.notes) add(0, 0x90, note, play_.velocity);
    return strike;
  }
  /// The same of a performance from a file, which begins again behind its last message.
  bool next_of_file() noexcept {
    if (next_ == file_.size()) at_ = 0, next_ = 0;
    bool strike = false;
    for (; next_ < file_.size() && file_[next_].sample < at_ + bdsm::kControlPeriod; ++next_) {
      const TimedMessage& m = file_[next_];
      add(static_cast<int>(m.sample - at_), m.bytes[0], m.bytes[1], m.bytes[2]);
      strike = strike || ((m.bytes[0] & 0xF0U) == 0x90U && m.bytes[2] > 0);
    }
    return strike;
  }
  void add(int offset, int status, int data1, int data2) noexcept {
    if (count_ == static_cast<int>(messages_.size())) return;  // more than a performance has in 32 samples
    bdsm::TimedMidi& m = messages_[static_cast<std::size_t>(count_++)];
    m = bdsm::TimedMidi{};
    m.offset = offset;
    m.size = 3;
    m.bytes[0] = static_cast<std::uint8_t>(status);
    m.bytes[1] = static_cast<std::uint8_t>(data1);
    m.bytes[2] = static_cast<std::uint8_t>(data2);
  }

  PianoPlay play_;                  ///< what is played
  std::vector<TimedMessage> file_;  ///< a performance's messages, in order
  std::array<bdsm::TimedMidi, 2 * bdsm::PianoSpec::kKeys> messages_{};  ///< the next 32 samples'
  int count_ = 0;                                                       ///< how many
  std::int64_t at_ = 0;                                                 ///< the samples of the play begun
  std::size_t next_ = 0;                                                ///< the file's next message
};

/// The default piano of 88 keys at 48 kHz (piano.hpp), a play of kPianoPlays on it, its two channels written
/// and nothing recorded. Its board is one unit of a job, or as many as `ranges` says. On the audio thread a
/// run calls events(), which fills the messages of the next 32 samples, job() and live().
template <class T>
class PianoLoad final : public Load {
 public:
  /// `ranges`: how the jobs of its step share out the board; `blocks`: it goes in blocks, and has none of
  /// those.
  PianoLoad(const PianoPlay& play, const bdsm::BoardRanges& ranges, bool blocks)
      : messages_(play), blocks_(blocks) {
    if (!messages_.ready()) return;
    const auto spec = std::make_unique<bdsm::PianoSpec>(bdsm::default_piano_spec(PianoMessages::kFs));
    spec->max_participants = bdsm::t21::kSceneParticipants;
    spec->board_ranges = ranges;
    spec->blocks = blocks;
    const std::size_t bytes = bdsm::Piano<T>::required_bytes(*spec);
    if (bytes == 0) return;
    arena_ = std::make_unique<bdsm::HeapArena>(bytes);
    ready_ = piano_->init(*arena_, *spec) == bdsm::Status::ok && piano_->blocks_ready() == blocks;
  }
  ~PianoLoad() override { (void)bind(nullptr, Watch::plain); }
  /// The piano built, and its performance was read.
  [[nodiscard]] bool ready() const noexcept { return ready_; }

  /// Also the start of a run: the piano at rest again, and the play from its first sample.
  [[nodiscard]] bool bind(bdsm::rt::Executor* ex, Watch watch) override {
    piano_->unbind_executor();
    piano_->reset();
    messages_.restart();
    if (ex == nullptr) return true;
    return (watch == Watch::probed
                ? piano_->template bind_executor<PhaseProbe>(*ex)
                : piano_->template bind_executor<bdsm::pools::TimedSpin>(*ex)) == bdsm::Status::ok;
  }
  bool events() override { return messages_.next(); }
  [[nodiscard]] bool job(int /*participants*/) override {  // as many as the executor has
    piano_->process(messages_.messages(), messages_.count(), out_[0].data(), out_[1].data(),
                    bdsm::kControlPeriod);
    return !piano_->executor_bound() || piano_->last_job_status() == bdsm::Status::ok;
  }
  [[nodiscard]] int live() const override {
    if (!blocks_) return load_detail::live_contacts(piano_->cluster());
    int flying = 0;  // in blocks a hammer costs the same whether its felt touches or not
    for (int k = 0; k < bdsm::PianoSpec::kKeys; ++k) flying += piano_->in_flight(k) ? 1 : 0;
    return flying;
  }

 private:
  PianoMessages messages_;                  ///< what is played
  bool blocks_ = false;                     ///< its strings go in blocks
  std::unique_ptr<bdsm::HeapArena> arena_;  ///< the piano's memory
  std::unique_ptr<bdsm::Piano<T>> piano_ = std::make_unique<bdsm::Piano<T>>();
  std::array<std::array<float, bdsm::kControlPeriod>, 2> out_{};  ///< the job's channels
  bool ready_ = false;                                            ///< ready()
};

/// The piano playing `play`: its board split in fours ("piano:chord"), or whole ("piano_whole:chord"), or
/// with its strings in blocks of 16 samples ("piano_blocks:chord"; ADR-0017). Null for no play's name.
template <class T>
[[nodiscard]] std::unique_ptr<Load> make_piano(std::string_view name) {
  const std::size_t colon = name.find(':');
  if (colon == std::string_view::npos) return nullptr;
  const std::string_view board = name.substr(0, colon);
  if (board != "piano" && board != "piano_whole" && board != "piano_blocks") return nullptr;
  for (const PianoPlay& play : kPianoPlays) {
    if (play.name != name.substr(colon + 1)) continue;
    auto load = std::make_unique<PianoLoad<T>>(
        play, board == "piano" ? bdsm::BoardRanges{4, 4} : bdsm::BoardRanges{}, board == "piano_blocks");
    return load->ready() ? std::move(load) : nullptr;
  }
  return nullptr;
}

// -- By name ------------------------------------------------------------------------------------------------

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

/// The load `name`: "key_beside_key" (PairLoad), the piano's (make_piano), or a scene, "<scene>:idle" without
/// its events. Null for no load's name, or one that did not build.
template <class T>
[[nodiscard]] std::unique_ptr<Load> make_load(std::string_view name) {
  if (name == "key_beside_key") {
    auto wired = make_scene<T>("wired_key");
    auto string = make_scene<T>("damped_key_60_k4");
    if (wired == nullptr || string == nullptr) return nullptr;
    auto pair = std::make_unique<PairLoad<T>>(std::move(wired), std::move(string));
    return pair->ready() ? std::move(pair) : nullptr;
  }
  if (auto piano = make_piano<T>(name)) return piano;
  constexpr std::string_view kIdle = ":idle";
  const bool idle = name.ends_with(kIdle);
  if (idle) name.remove_suffix(kIdle.size());
  auto scene = make_scene<T>(name);
  if (scene == nullptr) return nullptr;
  return std::make_unique<SceneLoad<T>>(std::move(scene), !idle);
}

}  // namespace bdsmbench
