#pragma once
// T21's lockstep driver: Leg A's frame (ADR-0003 7.3 and 7.4; the P3 plan, P3.1; read-tests.md
// 3.1, 3.3 and 3.6). A reference and a candidate step one scene, built from one seed, in lockstep,
// job by job, and every sample's records (records.hpp) are compared on bit patterns as the
// candidate goes; the final states by hash.
//
//   - Stepper: the one interface references and candidates implement. step_block(n) steps n
//     samples as one job (1 <= n <= kMaxJob, never across a host-update tick, max_job()),
//     applying the scene's events (its seed's schedule) at their samples and calling the observer
//     around every sample: begin_sample after the sample's events and before its step (T3's
//     energies on an audited sample), end_sample after the step and its tail. A candidate whose
//     outputs trail its cluster (defers_outputs) calls stepped at each sample's end and every
//     end_sample after the job's last sample, in order. begin_block and
//     end_block bracket an executor block's jobs. ReferenceStepper is the serial step as today's
//     API drives it (Scene::step: every cluster's step<Audit>(), every assembly's
//     process<Audit>(..., 1)), over every bank, port and contact (the live set of ADR-0003 4.4 off, and
//     with it the sub-stepped keys' short path, cluster_quiet.hpp); P3.3-P3.5's candidates implement the
//     same interface, so they join this driver instead of a second harness.
//   - Reference: the reference's side of a run. It steps the scene and leaves every sample's record.
//     SteppedReference is a Stepper of this tree, recorded as the candidate is. The other is the frozen
//     code's step (frozen.hpp; P1.2), whose scene is of other types: it brings its records, no scene.
//   - Lockstep: for each job the reference steps the job's samples first and leaves their records
//     in a LockstepBuffer, preallocated for kMaxJob = 32 samples (the records of a whole run do not
//     fit in memory: 571 KB a sample on the 88-hammer proxy); the candidate then steps the same job
//     and its observer fills its own record per sample and compares it with the buffer's, keeping
//     the first difference. Neither side allocates while it steps.
//   - Segmentation (seeded; the seed is in every report): executor blocks of a fixed length (1, 7,
//     32, 128, 1024) or drawn per block (1-1024); in a block, jobs of the longest length allowed
//     or drawn from 1 to it. A job never crosses a tick of any top-level cluster (the cluster's
//     own sample_time(), which a scene may start off zero), never holds an event that must fall
//     between jobs (every kind but the external efforts, which go through a job's input log from
//     P3.3), and never straddles the threaded part's start. Each job is audited or plain (Audit
//     is a job's template parameter from P3.3), drawn from the seed.
//   - Events are counted inside the threaded part (from RunConfig::threaded_from) and asserted:
//     the candidate took or refused every scheduled event of the part, kind by kind, took the
//     same as the reference, and the part holds every kind the run's schedule has.
//   - The floating-point mode is the run's, IEEE or flush-to-zero, and it is held (RunMode): whoever leaves
//     the thread in another one fails the run. Both sides step on this thread, so a step that left
//     flush-to-zero on would change the other side's arithmetic with its own, and the bits would agree.
//     (A scene that changes the mode itself, the same on both sides, says so: RunConfig::holds_mode.)
//   - Lanes: a run drives one scene, or several side by side (Lane, run_lanes): each its own reference,
//     candidate, records and report, every job cut for all of them. A job of several clusters is a
//     candidate with a lane per cluster (joint.hpp), stepped by its last lane's call.
//   - Every sample's records hold every state an accessor shows, every bank's modes included
//     (records.hpp), so the first difference is named at its sample, mode and all. The final
//     states are compared again per quantity by hash (nan1 and raw), which adds what a stepper
//     changes after its last sample's records (in end_block, say).
//   - A failure is named in full: scene, length, precision, FTZ or IEEE, P, policy, seed,
//     segmentation and audits, then the sample, part, quantity, index and both values in hex. NaN
//     payload differences are listed apart and do not fail.
//
// Sizes come from the environment, as BDSM_FUZZ_SCENES does: BDSM_T21_SIZE (quick, tsan or full; the
// TSan cut under a sanitizer), BDSM_T21_MAX_P (1-16; 4 under TSan, else 8, but where threads
// run, test_pool.hpp's max_p()), BDSM_T21_SEEDS (1-1000; 8
// at full, 1 under a sanitizer, else 2) and BDSM_T21_SCENE (one scene, for localizing). A value that
// does not parse is an error the test reports, never silently replaced.

#include <algorithm>
#include <bit>
#include <charconv>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <memory>
#include <optional>
#include <random>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include "bdsm/config.hpp"
#include "bdsm/rt/denormal.hpp"

#include "t21/census.hpp"
#include "t21/records.hpp"
#include "t21/scene.hpp"

namespace bdsm::t21 {

/// A job's samples at most, and the lockstep buffer's: a job never crosses a tick (4.8).
inline constexpr int kMaxJob = kControlPeriod;

/// Whether an event goes through a job's input log (the external efforts) rather than between jobs.
[[nodiscard]] constexpr bool inside_jobs(EventKind k) noexcept {
  return k == EventKind::bank_effort || k == EventKind::string_effort || k == EventKind::fast_bank_effort ||
         k == EventKind::fast_string_effort;
}

/// The callbacks a stepper makes around every sample (records.hpp fills from them).
template <class T>
class Observer {
 public:
  Observer() = default;
  Observer(const Observer&) = delete;
  Observer& operator=(const Observer&) = delete;
  virtual ~Observer() = default;
  /// Sample k's events are applied and its step has not run: T3's energies on an audited sample.
  virtual void begin_sample(std::int64_t k, bool audited) noexcept = 0;
  /// Sample k's step and its catch have run and its outputs are to come: from a stepper that defers
  /// them (Stepper::defers_outputs), whose end_sample calls follow the job's last sample; others need
  /// not call it.
  virtual void stepped(std::int64_t /*k*/, bool /*audited*/) noexcept {}
  /// Sample k's step and its tail (catch, outputs) have run.
  virtual void end_sample(std::int64_t k, bool audited) noexcept = 0;
};

/// A scene stepped by a reference or a candidate (the file comment).
template <class T>
class Stepper {
 public:
  Stepper() = default;
  Stepper(const Stepper&) = delete;
  Stepper& operator=(const Stepper&) = delete;
  virtual ~Stepper() = default;

  /// What steps the scene: "reference" for the serial step; a candidate's executor and policy.
  [[nodiscard]] virtual const char* policy() const noexcept = 0;
  [[nodiscard]] virtual int participants() const noexcept = 0;
  [[nodiscard]] virtual const Scene<T>& scene() const noexcept = 0;
  /// Why the stepper cannot run (nullptr if it can).
  [[nodiscard]] virtual const char* error() const noexcept = 0;
  /// Its jobs' outputs trail the cluster (an assembly's trailing output unit): the observer's stepped at
  /// each sample's step, and every end_sample of a job after its last sample's, in sample order
  /// (records.hpp's "Parts").
  [[nodiscard]] virtual bool defers_outputs() const noexcept { return false; }
  /// The next sample.
  [[nodiscard]] virtual std::int64_t position() const noexcept = 0;
  /// The longest job that may start at position(): to the next tick of any top-level cluster, at
  /// most kMaxJob and the samples left.
  [[nodiscard]] virtual int max_job() const noexcept = 0;
  virtual void begin_block(int /*samples*/) noexcept {}
  /// Steps samples [position(), position() + n) as one job, Audit = audit (the file comment).
  /// Refuses (false, nothing stepped) n outside [1, max_job()] or a stepper with an error().
  [[nodiscard]] virtual bool step_block(int n, bool audit, Observer<T>& obs) noexcept = 0;
  virtual void end_block() noexcept {}
  /// The events applied so far, by kind: those the scene took and those it refused.
  [[nodiscard]] virtual const EventCounts& taken() const noexcept = 0;
  [[nodiscard]] virtual const EventCounts& refused() const noexcept = 0;
};

/// The clusters whose clocks bound a job: Parts' and the assemblies', a group's fast cluster
/// excepted (its host steps it).
template <class T>
std::vector<const Cluster<T>*> top_clusters(const Parts<T>& p) {
  std::vector<const Cluster<T>*> out;
  const auto add = [&out](const Cluster<T>* c) {
    if (c == nullptr || c->owned_by_host() || std::find(out.begin(), out.end(), c) != out.end()) return;
    out.push_back(c);
  };
  for (const Cluster<T>* c : p.clusters) add(c);
  for (const KeyChord<T>* ch : p.chords) add(&ch->cluster());
  for (BridgeKey<T>* k : p.bridge_keys) add(&std::as_const(*k).cluster());
  for (StringKey<T>* k : p.string_keys) add(&std::as_const(*k).cluster());
  return out;
}

/// The reference: the serial step as today's API drives it, one sample at a time (Scene::step),
/// the events applied through the per-step calls before their sample (Scene::apply), its loops over every
/// bank, port and contact, and every sub-stepped key on its whole path (Cluster::set_live_set off: a
/// candidate keeps the default, so each run also shows that what the live set and the quiet keys leave out
/// changes no bit; ADR-0003 7.4's "P2 on/off"). Tests derive from it to inject changes (before_step,
/// after_step).
template <class T>
class ReferenceStepper : public Stepper<T> {
 public:
  explicit ReferenceStepper(std::unique_ptr<Scene<T>> scene) : scene_(std::move(scene)) {
    if (scene_ == nullptr) {
      error_ = "the scene could not be built";
      return;
    }
    const std::span<const Event> ev = scene_->events();
    for (std::size_t i = 0; i < ev.size(); ++i)
      if (ev[i].sample < 0 || ev[i].sample >= scene_->samples() ||
          (i > 0 && ev[i - 1].sample > ev[i].sample)) {
        error_ = "the scene's schedule is out of order or outside its run";
        return;
      }
    clusters_ = top_clusters(scene_->parts());
    for (const Cluster<T>* c : clusters_)
      ClusterTestAccess::mutable_cluster(*c).set_live_set(Cluster<T>::LiveSet::off);
  }

  [[nodiscard]] const char* policy() const noexcept override { return "reference"; }
  [[nodiscard]] int participants() const noexcept override { return 1; }
  [[nodiscard]] const Scene<T>& scene() const noexcept override { return *scene_; }
  [[nodiscard]] const char* error() const noexcept override { return error_; }
  [[nodiscard]] std::int64_t position() const noexcept override { return k_; }
  [[nodiscard]] int max_job() const noexcept override {
    if (error_ != nullptr) return 0;
    std::int64_t m = std::min<std::int64_t>(kMaxJob, scene_->samples() - k_);
    for (const Cluster<T>* c : clusters_) {
      const std::int64_t t = c->sample_time() % kControlPeriod;
      m = std::min<std::int64_t>(m, kControlPeriod - (t < 0 ? t + kControlPeriod : t));
    }
    return static_cast<int>(std::max<std::int64_t>(m, 0));
  }
  [[nodiscard]] bool step_block(int n, bool audit, Observer<T>& obs) noexcept override {
    if (error_ != nullptr || n < 1 || n > max_job()) return false;
    const std::span<const Event> ev = scene_->events();
    for (int i = 0; i < n; ++i, ++k_) {
      for (; next_ < ev.size() && ev[next_].sample == k_; ++next_) {
        const bool took = scene_->apply(ev[next_]);
        ++(took ? taken_ : refused_).n[static_cast<int>(ev[next_].kind)];
      }
      before_step(k_);
      obs.begin_sample(k_, audit);
      scene_->step(audit);
      after_step(k_);
      obs.end_sample(k_, audit);
    }
    return true;
  }
  [[nodiscard]] const EventCounts& taken() const noexcept override { return taken_; }
  [[nodiscard]] const EventCounts& refused() const noexcept override { return refused_; }

  /// The scene, as stepped so far, handed over: the stepper is done (null: it could not be built).
  [[nodiscard]] std::unique_ptr<Scene<T>> release() noexcept {
    error_ = "the scene was handed over";
    return std::move(scene_);
  }

 protected:
  /// Test hooks: before sample k's step (its events applied, begin_sample not called yet) and
  /// after it (end_sample not called yet).
  virtual void before_step(std::int64_t /*k*/) noexcept {}
  virtual void after_step(std::int64_t /*k*/) noexcept {}
  [[nodiscard]] Scene<T>& scene_for_test() noexcept { return *scene_; }

 private:
  std::unique_ptr<Scene<T>> scene_;
  std::vector<const Cluster<T>*> clusters_;
  const char* error_ = nullptr;
  std::int64_t k_ = 0;
  std::size_t next_ = 0;
  EventCounts taken_;
  EventCounts refused_;
};

/// The reference's records of one job: kMaxJob record slots, allocated once; slot i holds the
/// job's sample first + i. Its storage never moves.
class LockstepBuffer {
 public:
  static constexpr int kSamples = kMaxJob;

  explicit LockstepBuffer(std::size_t slot_words)
      : slot_words_(slot_words), words_(slot_words * static_cast<std::size_t>(kSamples), 0) {}

  [[nodiscard]] std::size_t slot_words() const noexcept { return slot_words_; }
  [[nodiscard]] std::size_t bytes() const noexcept { return words_.size() * sizeof(std::uint64_t); }
  [[nodiscard]] const std::uint64_t* data() const noexcept { return words_.data(); }
  /// Slot i (0 <= i < kSamples); an empty span outside.
  [[nodiscard]] std::span<std::uint64_t> slot(std::int64_t i) noexcept {
    if (i < 0 || i >= kSamples) return {};
    return {words_.data() + static_cast<std::size_t>(i) * slot_words_, slot_words_};
  }
  [[nodiscard]] std::span<const std::uint64_t> slot(std::int64_t i) const noexcept {
    if (i < 0 || i >= kSamples) return {};
    return {words_.data() + static_cast<std::size_t>(i) * slot_words_, slot_words_};
  }

 private:
  std::size_t slot_words_;
  std::vector<std::uint64_t> words_;
};

/// The observers' common bookkeeping: a job's samples [first, first + n) expected in order, each
/// begun and then ended; or, of a stepper that defers its outputs (deferred), each begun and then
/// stepped, and once the last has, each ended, in order. Anything else counts as an error (a stepper
/// that skipped, repeated or reordered a sample).
class JobSequence {
 public:
  void start(std::int64_t first, int n, bool deferred = false) noexcept {
    first_ = next_ = next_end_ = first;
    n_ = n;
    deferred_ = deferred;
    begun_ = false;
    errors_ = 0;
  }
  [[nodiscard]] bool complete() const noexcept {
    return errors_ == 0 && !begun_ && next_ == first_ + n_ && (!deferred_ || next_end_ == first_ + n_);
  }
  [[nodiscard]] int errors() const noexcept { return errors_; }

 protected:
  [[nodiscard]] bool deferred() const noexcept { return deferred_; }
  [[nodiscard]] bool first_of_job(std::int64_t k) const noexcept { return k == first_; }
  [[nodiscard]] bool last_of_job(std::int64_t k) const noexcept { return k == first_ + n_ - 1; }
  // The sample's slot index, or -1 (counted as an error).
  std::int64_t on_begin(std::int64_t k) noexcept {
    if (begun_ || k != next_ || k - first_ >= n_ || n_ > kMaxJob) {
      ++errors_;
      return -1;
    }
    begun_ = true;
    return k - first_;
  }
  std::int64_t on_end(std::int64_t k) noexcept {
    if (!begun_ || k != next_) {
      ++errors_;
      return -1;
    }
    begun_ = false;
    ++next_;
    return k - first_;
  }
  // A deferred sample's end, after every sample of the job has stepped (on_end takes its step).
  std::int64_t on_deferred_end(std::int64_t k) noexcept {
    if (begun_ || next_ != first_ + n_ || k != next_end_ || k >= first_ + n_) {
      ++errors_;
      return -1;
    }
    ++next_end_;
    return k - first_;
  }

 private:
  std::int64_t first_ = 0;
  std::int64_t next_ = 0;      // the next sample to begin (or, begun, to end; deferred: to step)
  std::int64_t next_end_ = 0;  // deferred: the next sample to end
  int n_ = 0;
  int errors_ = 0;
  bool begun_ = false;
  bool deferred_ = false;
};

/// The reference's observer: each sample's record into the buffer's slot.
template <class T>
class RecordingObserver final : public Observer<T>, public JobSequence {
 public:
  RecordingObserver(const Recorder<T>& rec, LockstepBuffer& buf) noexcept : rec_(rec), buf_(buf) {}
  void begin_sample(std::int64_t k, bool audited) noexcept override {
    const std::int64_t i = on_begin(k);
    if (i >= 0) rec_.fill_begin(buf_.slot(i), k, audited);
  }
  void end_sample(std::int64_t k, bool audited) noexcept override {
    const std::int64_t i = on_end(k);
    if (i >= 0) rec_.fill_end(buf_.slot(i), k, audited);
  }

 private:
  const Recorder<T>& rec_;
  LockstepBuffer& buf_;
};

/// The candidate's observer: each sample's record into its own slot (allocated once), compared at
/// once with the reference's in the buffer. Of a stepper that defers its outputs (start's deferred), in
/// two steps, each part where it can be read (records.hpp's "Parts"): as the sample has stepped, the
/// state (and before the step T3's energies, the FDN's only at the job's first sample, before the
/// trailing unit runs); after the job, the shown outputs, and at the job's last sample the trailing
/// state. A sample counts once, as differing if either step found a difference.
template <class T>
class ComparingObserver final : public Observer<T>, public JobSequence {
 public:
  ComparingObserver(const RecordLayouts& reference, const Recorder<T>& rec, const LockstepBuffer& buf,
                    Comparison& c)
      : ref_(reference), rec_(rec), buf_(buf), c_(c), slot_(rec.slot_words(), 0) {}
  void begin_sample(std::int64_t k, bool audited) noexcept override {
    if (on_begin(k) >= 0) rec_.fill_begin(slot_, k, audited, begin_mask(k));
  }
  void stepped(std::int64_t k, bool audited) noexcept override {
    if (!deferred()) return;
    const std::int64_t i = on_end(k);
    if (i < 0) return;
    rec_.fill_end(slot_, k, audited, part_bit(Part::state));
    const auto [failing, nans] = compare_parts(ref_, buf_.slot(i), std::span<const std::uint64_t>(slot_),
                                               begin_mask(k), part_bit(Part::state), c_);
    failing_[static_cast<std::size_t>(i)] = failing;
    nans_[static_cast<std::size_t>(i)] = nans;
  }
  void end_sample(std::int64_t k, bool audited) noexcept override {
    if (deferred()) return end_deferred(k, audited);
    const std::int64_t i = on_end(k);
    if (i < 0) return;
    rec_.fill_end(slot_, k, audited);
    compare_slot(ref_, buf_.slot(i), std::span<const std::uint64_t>(slot_), c_);
  }

 private:
  // The parts of T3's energies before sample k's step that can be read there.
  [[nodiscard]] PartMask begin_mask(std::int64_t k) const noexcept {
    return !deferred() || first_of_job(k) ? kAllParts : part_bit(Part::state);
  }
  void end_deferred(std::int64_t k, bool audited) noexcept {
    const std::int64_t i = on_deferred_end(k);
    if (i < 0) return;
    const PartMask mask = part_bit(Part::shown) | (last_of_job(k) ? part_bit(Part::trailing) : 0U);
    rec_.fill_begin(slot_, k, audited, 0);  // the slot opened for k: its header alone
    rec_.fill_end(slot_, k, audited, mask);
    const auto [failing, nans] =
        compare_parts(ref_, buf_.slot(i), std::span<const std::uint64_t>(slot_), 0, mask, c_);
    count_sample(failing + failing_[static_cast<std::size_t>(i)], nans + nans_[static_cast<std::size_t>(i)],
                 c_);
  }

  const RecordLayouts& ref_;
  const Recorder<T>& rec_;
  const LockstepBuffer& buf_;
  Comparison& c_;
  std::vector<std::uint64_t> slot_;
  std::int64_t failing_[kMaxJob] = {};  // deferred: what each sample's first step found
  std::int64_t nans_[kMaxJob] = {};
};

/// The reference's side of a lane: it steps the scene first, and leaves each sample's record for the
/// candidate's to be compared with (the file comment).
template <class T>
class Reference {
 public:
  Reference() = default;
  Reference(const Reference&) = delete;
  Reference& operator=(const Reference&) = delete;
  virtual ~Reference() = default;

  /// Why it cannot run (nullptr if it can).
  [[nodiscard]] virtual const char* error() const noexcept = 0;
  /// Its scene: the length, the samples, the schedule.
  [[nodiscard]] virtual Length length() const noexcept = 0;
  [[nodiscard]] virtual std::int64_t samples() const noexcept = 0;
  [[nodiscard]] virtual std::span<const Event> events() const noexcept = 0;
  /// The next sample, and the longest job that may start there (Stepper's).
  [[nodiscard]] virtual std::int64_t position() const noexcept = 0;
  [[nodiscard]] virtual int max_job() const noexcept = 0;

  /// Makes ready to leave its records in `records`, in the places that `candidate`'s layouts give them.
  /// Called once, before the first job. Empty, or what keeps the two from being compared.
  [[nodiscard]] virtual std::string open(const RecordLayouts& candidate, LockstepBuffer& records) = 0;
  /// The layouts of what it leaves, after open(): the candidate's, with a quantity that the reference does
  /// not have marked as not compared.
  [[nodiscard]] virtual const RecordLayouts& layouts() const noexcept = 0;

  virtual void begin_block(int /*samples*/) noexcept {}
  virtual void end_block() noexcept {}
  /// Steps samples [position(), position() + n) as one job and fills the first n slots. False if it could
  /// not. Allocates nothing.
  [[nodiscard]] virtual bool step(int n, bool audit) noexcept = 0;
  /// The final states' hashes, two words a quantity of layouts().final_layout(). False if they did not fit.
  [[nodiscard]] virtual bool hash_final(std::span<std::uint64_t> out) noexcept = 0;
  /// The events applied so far (Stepper's).
  [[nodiscard]] virtual const EventCounts& taken() const noexcept = 0;
  [[nodiscard]] virtual const EventCounts& refused() const noexcept = 0;
};

/// A stepper of this tree as the reference: the serial step (reference_of), or one that a test has changed.
template <class T>
class SteppedReference final : public Reference<T> {
 public:
  /// `stepper` is not null.
  explicit SteppedReference(std::unique_ptr<Stepper<T>> stepper) : stepper_(std::move(stepper)) {}

  [[nodiscard]] const char* error() const noexcept override { return stepper_->error(); }
  [[nodiscard]] Length length() const noexcept override { return stepper_->scene().length(); }
  [[nodiscard]] std::int64_t samples() const noexcept override { return stepper_->scene().samples(); }
  [[nodiscard]] std::span<const Event> events() const noexcept override { return stepper_->scene().events(); }
  [[nodiscard]] std::int64_t position() const noexcept override { return stepper_->position(); }
  [[nodiscard]] int max_job() const noexcept override { return stepper_->max_job(); }

  /// The same scene built twice has the same layouts, or something is wrong with one of them.
  [[nodiscard]] std::string open(const RecordLayouts& candidate, LockstepBuffer& records) override {
    recorder_.emplace(stepper_->scene().parts());
    if (!recorder_->same_layouts(candidate)) {
      const Layout& x = recorder_->end_layout(true);
      const std::size_t q = x.first_difference(candidate.end_layout(true));
      return "the records' layouts differ, at " +
             (q < x.quantities.size() ? x.quantities[q].name : std::string("the end of the reference's"));
    }
    observer_.emplace(*recorder_, records);
    return {};
  }
  [[nodiscard]] const RecordLayouts& layouts() const noexcept override { return *recorder_; }

  void begin_block(int samples) noexcept override { stepper_->begin_block(samples); }
  void end_block() noexcept override { stepper_->end_block(); }
  [[nodiscard]] bool step(int n, bool audit) noexcept override {
    observer_->start(stepper_->position(), n);
    return stepper_->step_block(n, audit, *observer_) && observer_->complete();
  }
  [[nodiscard]] bool hash_final(std::span<std::uint64_t> out) noexcept override {
    return recorder_->hash_final(out);
  }
  [[nodiscard]] const EventCounts& taken() const noexcept override { return stepper_->taken(); }
  [[nodiscard]] const EventCounts& refused() const noexcept override { return stepper_->refused(); }

 private:
  std::unique_ptr<Stepper<T>> stepper_;
  std::optional<Recorder<T>> recorder_;           // its scene's records, from open() on
  std::optional<RecordingObserver<T>> observer_;  // which this fills
};

/// How a run is cut into executor blocks and jobs (the file comment).
struct Segmentation {
  int block = 0;            ///< samples per block; 0: drawn per block from 1-1024
  bool drawn_jobs = false;  ///< each job's length drawn from 1 to the longest allowed (else the longest)

  [[nodiscard]] std::string name() const {
    return std::string("blocks=") + (block > 0 ? std::to_string(block) : std::string("drawn")) +
           (drawn_jobs ? ",jobs=drawn" : ",jobs=longest");
  }
};

/// Which jobs are audited: drawn from the seed (the default), none, all, or every other job.
enum class Audits : std::uint8_t { drawn, plain, audited, alternate };

[[nodiscard]] constexpr const char* audits_name(Audits a) noexcept {
  switch (a) {
    case Audits::drawn:
      return "drawn";
    case Audits::plain:
      return "plain";
    case Audits::audited:
      return "audited";
    case Audits::alternate:
      return "alternate";
  }
  return "?";
}

/// One configuration of a run: what a report names.
struct RunConfig {
  std::string scene;
  Length length = Length::quick;
  std::string precision;
  bool ftz = false;
  bool holds_mode = true;  ///< false: the scene sets the thread's mode itself, sample by sample
  std::uint64_t seed = 1;
  Segmentation segmentation;
  Audits audits = Audits::drawn;
  std::int64_t threaded_from = 0;  ///< the threaded part: [threaded_from, samples)
  // Filled from the candidate by its Lane.
  int participants = 0;
  std::string policy;

  [[nodiscard]] std::string name() const {
    return "scene=" + scene + " length=" + length_name(length) + " precision=" + precision +
           " fp=" + (ftz ? "ftz" : "ieee") + " P=" + std::to_string(participants) + " policy=" + policy +
           " seed=" + std::to_string(seed) + " segmentation=" + segmentation.name() +
           " audits=" + audits_name(audits);
  }
};

/// A run's outcome.
struct RunReport {
  RunConfig config;
  bool ok = false;
  std::string failure;      ///< the first failure, named in full (empty when ok)
  Comparison samples;       ///< the per-sample comparison (its layouts are gone: names below)
  std::string first_name;   ///< the first failing difference's quantity
  std::string first_text;   ///< and the difference named in full (records.hpp's describe)
  std::string nan_name;     ///< the first NaN payload difference's quantity
  std::string nan_listing;  ///< NaN payload differences, listed apart (empty if none)
  std::size_t final_quantities = 0;
  std::size_t final_differences = 0;      ///< quantities whose nan1 hashes differ
  std::size_t final_nan_differences = 0;  ///< quantities whose raw hashes alone differ (listed apart)
  std::string final_first;                ///< the first differing final quantity
  std::int64_t samples_run = 0;
  std::int64_t blocks = 0;
  std::int64_t jobs = 0;
  std::int64_t audited_jobs = 0;
  int longest_job = 0;
  int shortest_job = kMaxJob;
  EventCounts scheduled;  ///< the schedule's events in the threaded part
  EventCounts taken;      ///< the candidate's, in the threaded part
  EventCounts refused;
  EventCounts reference_taken;  ///< the reference's, in the threaded part
  EventCounts reference_refused;
  std::size_t slot_words = 0;
  /// The quantities not compared, by name: those the reference does not have, or that a test left out
  /// (Reference::layouts).
  std::vector<std::string> not_compared;
  std::size_t buffer_bytes = 0;
  std::size_t clusters = 0, banks = 0, strings = 0;
  double seconds = 0.0;  ///< the lockstep's wall time (both steppers, the records and the comparison)

  [[nodiscard]] std::string summary() const {
    std::string s =
        config.name() + (ok ? ": ok" : ": FAILED") + "; samples " + std::to_string(samples_run) +
        ", blocks " + std::to_string(blocks) + ", jobs " + std::to_string(jobs) + " (" +
        std::to_string(audited_jobs) + " audited, " + std::to_string(shortest_job) + "-" +
        std::to_string(longest_job) + " samples), events " + std::to_string(taken.total()) + " taken " +
        std::to_string(refused.total()) + " refused of " + std::to_string(scheduled.total()) + ", record " +
        std::to_string(slot_words) + " words" +
        (not_compared.empty() ? std::string()
                              : " (" + std::to_string(not_compared.size()) + " quantities not compared, " +
                                    not_compared.front() + " the first)") +
        ", buffer " + std::to_string(buffer_bytes) + " bytes, objects " + std::to_string(clusters) +
        " clusters " + std::to_string(banks) + " banks " + std::to_string(strings) +
        " strings, differing samples " + std::to_string(samples.differing_samples) + " (NaN bits only " +
        std::to_string(samples.nan_samples) + "), final quantities " + std::to_string(final_quantities) +
        " differing " + std::to_string(final_differences) + " (NaN bits only " +
        std::to_string(final_nan_differences) + "), " + std::to_string(seconds) + " s";
    if (!nan_listing.empty()) s += "; listed apart: " + nan_listing;
    if (!failure.empty()) s += "; " + failure;
    return s;
  }
};

template <class T>
using StepperFactory = std::function<std::unique_ptr<Stepper<T>>()>;

/// The serial reference of a library entry at a length and seed.
template <class T>
StepperFactory<T> reference_of(const SceneEntry<T>& e, Length length, std::uint64_t seed) {
  return [&e, length, seed]() -> std::unique_ptr<Stepper<T>> {
    return std::make_unique<ReferenceStepper<T>>(e.build(length, seed));
  };
}

namespace detail {

[[nodiscard]] inline bool same_events(std::span<const Event> a, std::span<const Event> b) noexcept {
  if (a.size() != b.size()) return false;
  for (std::size_t i = 0; i < a.size(); ++i)
    if (a[i].sample != b[i].sample || a[i].kind != b[i].kind || a[i].a != b[i].a || a[i].b != b[i].b ||
        std::bit_cast<std::uint64_t>(a[i].value) != std::bit_cast<std::uint64_t>(b[i].value))
      return false;
  return true;
}

[[nodiscard]] inline EventCounts minus(const EventCounts& a, const EventCounts& b) noexcept {
  EventCounts d;
  for (int k = 0; k < kEventKinds; ++k) d.n[k] = a.n[k] - b.n[k];
  return d;
}

[[nodiscard]] inline std::string counts_text(const EventCounts& c) {
  std::string s;
  for (int k = 0; k < kEventKinds; ++k)
    if (c.n[k] != 0)
      s += std::string(s.empty() ? "" : ",") + event_name(static_cast<EventKind>(k)) + "=" +
           std::to_string(c.n[k]);
  return s.empty() ? "none" : s;
}

}  // namespace detail

/// The floating-point mode of a run, on the thread that steps it (the file comment says why it is held).
class RunMode {
 public:
  /// Sets the run's mode: IEEE, or that with flush-to-zero.
  explicit RunMode(bool ftz) noexcept : came_with_(rt::fp_control_copy()) {
    rt::write_fp_control(kIeee);
    if (ftz) flushing_.emplace();
    mode_ = found_ = rt::fp_control_copy();
  }
  /// Leaves the thread in IEEE's mode, whatever it came with, so that a later run does not begin with it.
  ~RunMode() {
    flushing_.reset();
    rt::write_fp_control(kIeee);
  }
  RunMode(const RunMode&) = delete;
  RunMode& operator=(const RunMode&) = delete;

  /// Whether the thread came to the run in IEEE's mode, as every thread begins. If not, what it did before,
  /// building the scenes among it, left another.
  [[nodiscard]] bool came_clean() const noexcept { return came_with_ == kIeee; }
  /// Whether the thread still has the run's mode. If not, it is given it again.
  [[nodiscard]] bool kept() noexcept {
    found_ = rt::fp_control_copy();
    if (found_ == mode_) return true;
    rt::write_fp_control(mode_);
    return false;
  }
  /// For a report: the control register that came_clean() or kept() found wrong, and the right one.
  [[nodiscard]] std::string wrong() const {
    const auto hex = [](std::uint64_t v) {
      char s[24];
      std::snprintf(s, sizeof s, "0x%llx", static_cast<unsigned long long>(v));
      return std::string(s);
    };
    return came_clean() ? hex(found_) + ", not the run's " + hex(mode_)
                        : hex(came_with_) + ", not a thread's first " + hex(kIeee);
  }

 private:
  /// The control register of a thread that nobody has changed: to nearest, subnormals kept, no exception
  /// trapped.
#if defined(BDSM_DENORMAL_X86)
  static constexpr std::uint64_t kIeee = 0x1F80;
#else
  static constexpr std::uint64_t kIeee = 0;
#endif
  std::uint64_t came_with_;                ///< the register before the run
  std::uint64_t mode_ = 0;                 ///< the run's
  std::uint64_t found_ = 0;                ///< what kept() saw last
  std::optional<DenormalGuard> flushing_;  ///< flush-to-zero, if the run has it
};

/// One scene of a run (a lane) and its two steppers: the reference's records of each job kept in a buffer,
/// the candidate's compared with them sample by sample, the final states by hash, the events counted, and the
/// report. run_lanes drives one or several side by side (run_lockstep: one; joint.hpp: one per cluster of a
/// job of several clusters, whose candidates step in one job). Built allocating; its per-sample path (the
/// steppers' observers) allocates nothing.
template <class T>
class Lane {
 public:
  /// The lane of a reference and a candidate, from the sample they stand at (position(), the same for both),
  /// with `config`'s names and threaded part. Two that are null, refused (error()) or of two scenes fail the
  /// report, and no run starts with such a lane.
  Lane(const RunConfig& config, std::unique_ptr<Reference<T>> reference,
       std::unique_ptr<Stepper<T>> candidate)
      : ref_(std::move(reference)), cand_(std::move(candidate)) {
    r_.config = config;
    if (ref_ == nullptr || cand_ == nullptr) {
      fail("a stepper could not be built");
      return;
    }
    r_.config.participants = cand_->participants();
    r_.config.policy = cand_->policy();
    if (ref_->error() != nullptr || cand_->error() != nullptr) {
      fail(std::string("a stepper cannot run: ") +
           (ref_->error() != nullptr ? ref_->error() : cand_->error()));
      return;
    }
    // One scene twice: the length, the schedule, the sample both stand at, the records' layouts.
    const Scene<T>& cs = cand_->scene();
    if (cs.samples() != ref_->samples() || !detail::same_events(ref_->events(), cs.events()) ||
        cs.length() != ref_->length() || ref_->position() != cand_->position()) {
      fail("the reference's and the candidate's scenes differ (length, samples or schedule)");
      return;
    }
    k_ = first_ = ref_->position();
    if (config.threaded_from < first_ || config.threaded_from > cs.samples()) {
      fail("threaded_from outside the run");
      return;
    }
    crec_.emplace(cs.parts());
    buf_.emplace(crec_->slot_words());
    const std::string apart = ref_->open(*crec_, *buf_);
    if (!apart.empty()) {
      fail(apart);
      return;
    }
    opened_ = true;
    r_.slot_words = crec_->slot_words();
    r_.clusters = crec_->plan().clusters();
    r_.banks = crec_->plan().banks();
    r_.strings = crec_->plan().strings();
    r_.buffer_bytes = buf_->bytes();
    for (const Layout* l : {&ref_->layouts().begin_layout(), &ref_->layouts().end_layout(true)})
      for (const Quantity& q : l->quantities)
        if (!q.compared) r_.not_compared.push_back(q.name);
    cobs_.emplace(ref_->layouts(), *crec_, *buf_, r_.samples);
    final_ref_.assign(crec_->final_words(), 0);
    final_cand_.assign(crec_->final_words(), 0);
  }
  /// The same with a stepper of this tree as the reference.
  Lane(const RunConfig& config, std::unique_ptr<Stepper<T>> reference, std::unique_ptr<Stepper<T>> candidate)
      : Lane(config,
             reference == nullptr ? nullptr : std::make_unique<SteppedReference<T>>(std::move(reference)),
             std::move(candidate)) {}
  Lane(const Lane&) = delete;
  Lane& operator=(const Lane&) = delete;

  /// The lane has failed.
  [[nodiscard]] bool failed() const noexcept { return !r_.failure.empty(); }
  /// The lane fails for `why`; the first reason stays.
  void fail(const std::string& why) {
    if (r_.failure.empty()) r_.failure = r_.config.name() + ": " + why;
  }
  /// The samples from here to the scene's end.
  [[nodiscard]] std::int64_t samples_left() const noexcept { return cand_->scene().samples() - k_; }

  /// A block of `samples` samples opened on both steppers, and closed.
  void begin_block(int samples) noexcept {
    ref_->begin_block(samples);
    cand_->begin_block(samples);
    ++r_.blocks;
  }
  void end_block() noexcept {
    ref_->end_block();
    cand_->end_block();
  }
  /// The longest job from here, `most` at most: to the next tick of the steppers' clusters, the next event
  /// that must fall between jobs, and the threaded part's start.
  [[nodiscard]] std::int64_t longest_job(std::int64_t most) {
    if (k_ == r_.config.threaded_from) snap();
    std::int64_t n = std::min<std::int64_t>({most, ref_->max_job(), cand_->max_job()});
    const std::span<const Event> ev = cand_->scene().events();
    for (; split_ < ev.size() && (ev[split_].sample <= k_ || inside_jobs(ev[split_].kind)); ++split_) {
    }
    if (split_ < ev.size()) n = std::min<std::int64_t>(n, ev[split_].sample - k_);
    if (k_ < r_.config.threaded_from) n = std::min<std::int64_t>(n, r_.config.threaded_from - k_);
    return n;
  }
  /// The reference's job of n samples from here, recorded.
  void step_reference(int n, bool audit) {
    if (!ref_->step(n, audit)) fail_job("reference", n);
  }
  /// The candidate's, compared as it goes: true, or the lane failed. A joint candidate runs its job with its
  /// last lane's call, so check_candidate comes after every lane's.
  bool step_candidate(int n, bool audit) {
    cobs_->start(k_, n, cand_->defers_outputs());
    if (cand_->step_block(n, audit, *cobs_)) return true;
    fail_job("candidate", n);
    return false;
  }
  /// The candidate's job of n samples shown whole; then the lane stands behind it.
  void check_candidate(int n, bool audit) {
    if (!cobs_->complete()) {
      fail_job("candidate", n);
      return;
    }
    ++r_.jobs;
    r_.audited_jobs += audit ? 1 : 0;
    r_.longest_job = std::max(r_.longest_job, n);
    r_.shortest_job = std::min(r_.shortest_job, n);
    k_ += n;
  }
  /// The final states' hashes, under the run's floating-point mode (a walk computes a few values on access:
  /// the volume velocity); `whole`: the run came to its end.
  void hash_final(bool whole) {
    r_.samples_run = k_ - first_;
    whole_ = whole;
    if (!whole) return;
    if (k_ == r_.config.threaded_from) snap();
    hashed_ = ref_->hash_final(final_ref_);
    if (!crec_->hash_final(final_cand_)) hashed_ = false;
  }
  /// The report, written once the steppers have stopped: the samples' differences, the final states', the
  /// events of the threaded part.
  RunReport report(double seconds) {
    r_.seconds = seconds;
    if (!failed() && !whole_) fail("the run stopped at sample " + std::to_string(k_));
    if (opened_) {
      report_samples();
      if (whole_) report_final();
      report_events();
    }
    r_.ok = !failed();
    return r_;
  }

 private:
  /// The lane fails at a job of n samples that `whose` stepper ("reference" or "candidate") refused or broke.
  void fail_job(const char* whose, int n) {
    const char* const why = std::string_view(whose) == "candidate" ? cand_->error() : ref_->error();
    fail("the " + std::string(whose) + " refused or broke the job of samples " + std::to_string(k_) + "-" +
         std::to_string(k_ + n - 1) + (why != nullptr ? std::string(" (") + why + ")" : std::string()));
  }
  // The counts of events at the threaded part's start.
  void snap() {
    ref_taken0_ = ref_->taken();
    ref_refused0_ = ref_->refused();
    taken0_ = cand_->taken();
    refused0_ = cand_->refused();
    snapped_ = true;
  }
  // The samples' differences: the first named in full, the NaNs of other bits listed apart.
  void report_samples() {
    if (r_.samples.structure_errors > 0)
      fail(std::string("records that do not line up at sample ") +
           std::to_string(r_.samples.structure_sample) + ": " +
           (r_.samples.structure != nullptr ? r_.samples.structure : "?"));
    if (r_.samples.differing_words > 0) {
      r_.first_text = describe(r_.samples.first);
      r_.first_name = r_.samples.first.layout->quantities[r_.samples.first.quantity].name;
      fail(std::to_string(r_.samples.differing_samples) + " samples differ (" +
           std::to_string(r_.samples.differing_words) + " values), the first at " + r_.first_text);
    }
    if (r_.samples.nan_words > 0) {
      r_.nan_name = r_.samples.first_nan.layout->quantities[r_.samples.first_nan.quantity].name;
      r_.nan_listing = std::to_string(r_.samples.nan_words) + " values are NaNs of other bits (" +
                       std::to_string(r_.samples.nan_samples) +
                       " samples with no other difference), the first at " + describe(r_.samples.first_nan);
    }
    // The records' layouts die with the recorders: a report keeps names only.
    r_.samples.first.layout = nullptr;
    r_.samples.first_nan.layout = nullptr;
  }
  // The final states, by hash.
  void report_final() {
    if (!hashed_) {
      fail("a final walk did not match its layout");
      return;
    }
    const Layout& l = ref_->layouts().final_layout();
    for (std::size_t q = 0; q < l.quantities.size(); ++q) {
      if (!l.quantities[q].compared) continue;
      ++r_.final_quantities;
      if (final_ref_[2 * q] != final_cand_[2 * q]) {
        if (r_.final_differences++ == 0) r_.final_first = l.quantities[q].name;
      } else if (final_ref_[2 * q + 1] != final_cand_[2 * q + 1]) {
        ++r_.final_nan_differences;
      }
    }
    if (r_.final_differences > 0)
      fail(std::to_string(r_.final_differences) + " final states differ by hash, the first " +
           r_.final_first +
           (r_.samples.passed() ? " (every sample's records agreed: a change after the last sample's)" : ""));
    if (r_.final_nan_differences > 0)
      r_.nan_listing += std::string(r_.nan_listing.empty() ? "" : "; ") +
                        std::to_string(r_.final_nan_differences) + " final states differ in NaN bits alone";
  }
  // The events in the threaded part, asserted.
  void report_events() {
    if (!snapped_) {
      fail("the threaded part never started");
      return;
    }
    const std::span<const Event> ev = cand_->scene().events();
    r_.scheduled = count_events(ev, r_.config.threaded_from, k_);
    r_.taken = detail::minus(cand_->taken(), taken0_);
    r_.refused = detail::minus(cand_->refused(), refused0_);
    r_.reference_taken = detail::minus(ref_->taken(), ref_taken0_);
    r_.reference_refused = detail::minus(ref_->refused(), ref_refused0_);
    if (!whole_) return;
    for (int kind = 0; kind < kEventKinds; ++kind)
      if (r_.taken.n[kind] + r_.refused.n[kind] != r_.scheduled.n[kind] ||
          r_.taken.n[kind] != r_.reference_taken.n[kind] ||
          r_.refused.n[kind] != r_.reference_refused.n[kind]) {
        fail("events in the threaded part: scheduled " + detail::counts_text(r_.scheduled) +
             ", the candidate took " + detail::counts_text(r_.taken) + " and refused " +
             detail::counts_text(r_.refused) + ", the reference took " +
             detail::counts_text(r_.reference_taken) + " and refused " +
             detail::counts_text(r_.reference_refused));
        break;
      }
    if ((count_events(ev).kinds() & ~r_.scheduled.kinds()) != 0)
      fail("the threaded part misses event kinds the run has: it holds " + detail::counts_text(r_.scheduled));
  }

  std::unique_ptr<Reference<T>> ref_;                          // the reference
  std::unique_ptr<Stepper<T>> cand_;                           // the candidate
  RunReport r_;                                                // the lane's report
  std::optional<Recorder<T>> crec_;                            // the candidate's records
  std::optional<LockstepBuffer> buf_;                          // the reference's of the running job
  std::optional<ComparingObserver<T>> cobs_;                   // which this compares, into r_.samples
  std::vector<std::uint64_t> final_ref_, final_cand_;          // the final states' hashes, two words each
  std::int64_t first_ = 0;                                     // the lane's first sample in its scene
  std::int64_t k_ = 0;                                         // the next
  std::size_t split_ = 0;                                      // the next event that must fall between jobs
  EventCounts ref_taken0_, ref_refused0_, taken0_, refused0_;  // at the threaded part's start
  bool opened_ = false;                                        // the two can be compared
  bool snapped_ = false;                                       // those were taken
  bool whole_ = false;                                         // the run came to its end
  bool hashed_ = false;                                        // every final walk matched its layout
};

/// Steps every lane's reference and candidate in lockstep, job by job (the file comment), for as many samples
/// as the shortest lane has, and returns each lane's report. A job is cut for every lane's ticks and events;
/// the segmentation, the audits and the floating-point mode are `config`'s, drawn from its seed. The run
/// stops with the first lane that fails (the others then report where it stopped).
template <class T>
std::vector<RunReport> run_lanes(std::span<const std::unique_ptr<Lane<T>>> lanes, const RunConfig& config) {
  const auto going = [&lanes] {
    return std::none_of(lanes.begin(), lanes.end(), [](const auto& l) { return l->failed(); });
  };
  std::int64_t N = lanes.empty() || !going() ? 0 : lanes[0]->samples_left();
  if (N > 0)
    for (const auto& l : lanes) N = std::min(N, l->samples_left());
  std::mt19937_64 rng(config.seed * 0x9E3779B97F4A7C15ULL + 0x7432315f73656773ULL);
  std::int64_t k = 0;
  std::int64_t jobs = 0;
  const auto t0 = std::chrono::steady_clock::now();
  if (going()) {
    RunMode mode(config.ftz);  // for the stepping; the scenes are built, in whatever mode their caller had
    if (!mode.came_clean())
      for (const auto& l : lanes) l->fail("the run began in another floating-point mode: " + mode.wrong());
    const auto hold = [&](Lane<T>& l, const char* who) {
      if (config.holds_mode && !mode.kept())
        l.fail(std::string(who) + " left the thread in another floating-point mode, in the job from sample " +
               std::to_string(k) + ": " + mode.wrong());
    };
    while (k < N && going()) {
      const std::int64_t block =
          std::min<std::int64_t>(config.segmentation.block > 0 ? config.segmentation.block
                                                               : 1 + static_cast<std::int64_t>(rng() % 1024),
                                 N - k);
      for (const auto& l : lanes) {
        l->begin_block(static_cast<int>(block));
        hold(*l, "a block's beginning");
      }
      const std::int64_t block_end = k + block;
      while (k < block_end && going()) {
        // The job: as long as every lane allows, or drawn up to that; audited or plain.
        std::int64_t n = std::min<std::int64_t>(kMaxJob, block_end - k);
        for (const auto& l : lanes) n = l->longest_job(n);
        if (n < 1) {
          for (const auto& l : lanes) l->fail("no job fits at sample " + std::to_string(k));
          break;
        }
        if (config.segmentation.drawn_jobs)
          n = 1 + static_cast<std::int64_t>(rng() % static_cast<std::uint64_t>(n));
        const bool drawn = (rng() & 1U) != 0;
        const bool audit = config.audits == Audits::drawn     ? drawn
                           : config.audits == Audits::audited ? true
                           : config.audits == Audits::plain   ? false
                                                              : jobs % 2 == 1;
        // The references, each alone; then the candidates, whose last call runs a joint job.
        const int jn = static_cast<int>(n);
        for (const auto& l : lanes) {
          l->step_reference(jn, audit);
          hold(*l, "the reference");
        }
        if (!going()) break;
        for (const auto& l : lanes) {
          const bool stepped = l->step_candidate(jn, audit);
          hold(*l, "the candidate");
          if (!stepped) break;
        }
        if (!going()) break;
        for (const auto& l : lanes) l->check_candidate(jn, audit);
        if (!going()) break;
        ++jobs;
        k += n;
      }
      for (const auto& l : lanes) {
        l->end_block();
        hold(*l, "a block's end");
      }
    }
    for (const auto& l : lanes) l->hash_final(k == N);
  }
  const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
  std::vector<RunReport> reports;
  for (const auto& l : lanes) reports.push_back(l->report(seconds));
  return reports;
}

/// Runs one lane over the scene's whole length (the file comment) and reports. Allocates at setup only: the
/// per-sample path (the two sides' records) does not.
template <class T>
RunReport run_lane(std::unique_ptr<Lane<T>> lane, const RunConfig& config) {
  std::vector<std::unique_ptr<Lane<T>>> lanes;
  lanes.push_back(std::move(lane));
  return run_lanes<T>(lanes, config).front();
}
/// Runs a reference and a candidate, both steppers of this tree, in lockstep.
template <class T>
RunReport run_lockstep(const StepperFactory<T>& make_reference, const StepperFactory<T>& make_candidate,
                       const RunConfig& config) {
  return run_lane<T>(std::make_unique<Lane<T>>(config, make_reference ? make_reference() : nullptr,
                                               make_candidate ? make_candidate() : nullptr),
                     config);
}

// ---- sizes from the environment ------------------------------------------------------------------

/// The check's sizes (the file comment).
struct Sizes {
  Length length = Length::quick;
  int max_p = 8;
  int seeds = 2;
  std::string scene;  ///< one scene (BDSM_T21_SCENE), or every scene (empty)
  std::string error;  ///< the variables that did not parse, named (empty if none)
};

namespace detail {

[[nodiscard]] inline bool parse_int(std::string_view s, int lo, int hi, int& out) noexcept {
  int v = 0;
  const auto [p, ec] = std::from_chars(s.data(), s.data() + s.size(), v);
  if (ec != std::errc{} || p != s.data() + s.size() || v < lo || v > hi) return false;
  out = v;
  return true;
}

}  // namespace detail

/// The sizes from the four variables' values (nullptr: unset). sanitized: the default length is
/// the TSan cut; tsan: the default participant bound is 4.
[[nodiscard]] inline Sizes parse_sizes(const char* size, const char* max_p, const char* seeds,
                                       const char* scene, bool sanitized, bool tsan) {
  Sizes z;
  z.length = sanitized ? Length::tsan : Length::quick;
  z.max_p = tsan ? 4 : 8;
  const auto bad = [&z](const char* var, const char* value, const char* want) {
    z.error += std::string(z.error.empty() ? "" : "; ") + var + "=\"" + value + "\": " + want;
  };
  if (size != nullptr && !parse_length(size, z.length)) bad("BDSM_T21_SIZE", size, "not quick, tsan or full");
  z.seeds = z.length == Length::full ? 8 : sanitized ? 1 : 2;
  if (max_p != nullptr && !detail::parse_int(max_p, 1, 16, z.max_p))
    bad("BDSM_T21_MAX_P", max_p, "not an integer in 1-16");
  if (seeds != nullptr && !detail::parse_int(seeds, 1, 1000, z.seeds))
    bad("BDSM_T21_SEEDS", seeds, "not an integer in 1-1000");
  if (scene != nullptr) {
    z.scene = scene;
    if (z.scene.empty()) bad("BDSM_T21_SCENE", scene, "empty");
  }
  return z;
}

/// The sizes from the environment.
[[nodiscard]] inline Sizes sizes_from_env(bool sanitized, bool tsan) {
  return parse_sizes(std::getenv("BDSM_T21_SIZE"), std::getenv("BDSM_T21_MAX_P"),
                     std::getenv("BDSM_T21_SEEDS"), std::getenv("BDSM_T21_SCENE"), sanitized, tsan);
}

}  // namespace bdsm::t21
