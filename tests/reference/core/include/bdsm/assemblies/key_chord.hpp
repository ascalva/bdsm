#pragma once
// -- Assemblies / KeyChord: several piano keys on one two-axis bridge, in one cluster -----------------------
// OBJECT:    a chord of up to 16 piano keys (their hammers, unison strings and felt contacts) on one
//            two-axis bridge of a shared board, every part in one cluster (a sub-stepped key's hammer,
//            strings and contacts in a fast cluster of its own, held by it), rendered as the board's
//            volume velocity; serially, or as its cluster's jobs on a bound executor.
// INVARIANT: process() through jobs gives the bits of the serial process() (outputs, states, the
//            catch, the balance, the observed doubles) at every participant count; the observer
//            changes nothing (assembly_process.hpp); with Audit the per-sample balance E+ - E =
//            ext_work - dissipated - caught holds to the cluster's T3 bound (max_balance_error).
// ENFORCED:  structural (the serial loop and the job's hooks call one set of per-sample functions:
//            sample_energy, catch_hammers, end_sample); test: test_assembly_process.cpp's "KeyChord: the
//            observer sees each output in double, the bits process() casts, and changes nothing", "the
//            assemblies through jobs give the serial process()'s bits, serial executors" and its
//            threaded twin; test_substep.cpp and test_substep_review.cpp (the chords' sub-stepping and
//            their balance).
// SEE:       ADR-0002 4 (the two-axis bridge), 6 (sub-stepping); assembly_process.hpp (the observer and
//            the job path); cluster.hpp and cluster_job.hpp (the cluster and its job); string_key.hpp
//            (the keys' specs, the catch).
//
// KeyChord: several piano keys on one two-axis bridge (ADR-0002 sections 4 and 6), the test and
// benchmark assembly of step A6 for chords: every key's strings on its segment of one shared
// board (the stand-in, or any BoardDescription), each key at the host rate or sub-stepped
// (StringKeySpec::substeps), all in one cluster whose host solve couples them (ADR-0002 8.3 B6:
// a sub-stepped key's contacts are internal, the host-rate keys' contacts are solved by the one
// joint Newton over all of them, ADR-0001 5.4). The board carries its high-band elements (on by
// default) but no FDN tail, and the output is the board's volume velocity (the radiation proxy
// of step A1). The piano builder (step A5) assembles the full keyboard; this assembly is its
// small stand-in for the sub-stepping tests and BM_TopChordFF.

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>

#include "bdsm/assemblies/assembly_process.hpp"
#include "bdsm/assemblies/board_standin.hpp"
#include "bdsm/assemblies/bridge.hpp"
#include "bdsm/assemblies/standin_board.hpp"
#include "bdsm/assemblies/string_key.hpp"
#include "bdsm/config.hpp"
#include "bdsm/junctions/cluster.hpp"
#include "bdsm/junctions/multi_cluster_job.hpp"
#include "bdsm/resonators/cb_string.hpp"
#include "bdsm/resonators/modal_bank.hpp"
#include "bdsm/resonators/string_modes.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/rt/job.hpp"

namespace bdsm {

struct KeyChordSpec {
  static constexpr int kMaxKeys = 16;
  int keys = 0;
  /// Each key's strings, unison, detunes, hammer and substeps (0: host rate). Every key's fs
  /// must equal fs; its board, horizontal_admittance_factor, attach_to_board and max_participants
  /// are not used (each polarization on its own row, weight 1, as BridgeKey's; the chord's cluster
  /// takes the chord's bound).
  StringKeySpec key[kMaxKeys];
  /// The segment each key's strings land on; -1: the board's own segment for its note.
  int segment[kMaxKeys] = {-1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1};
  bool high_band = true;          ///< the board's high-band elements (default_high_band), 64 at most
  HighBandRules high_band_rules;  ///< their sizes: 4 M / n here; the piano's are standin_high_band_rules
  double output_gain = 4.0;       ///< volume velocity [m^3/s] (or segment 0's velocity) to the output
  double fs = 48000.0;
  /// The participant bound of the chord's cluster (Cluster::Capacity::max_participants), 0 ..
  /// rt::JobPlan::kMaxParticipants; 0: no job path. Fixed at init(), whose prepare() builds the
  /// cluster's job plan for it. The keys' own (StringKeySpec::max_participants) are not used.
  int max_participants = 1;
  /// The board's passes split into units of the chord's jobs (BoardRanges; 1 and 1: whole). Fixed at init().
  BoardRanges board_ranges;
  /// Each string of the host-rate keys a unit of its own in the chord's jobs, its row in the strings form
  /// (Cluster::set_string_units; job_plan.hpp's "The strings form"); false, the default: a row is one unit
  /// with its strings. It changes no bit; without a job path it asks nothing. Fixed at init().
  bool string_units = false;
};

template <class T>
class KeyChord {
 public:
  static constexpr int kMaxKeys = KeyChordSpec::kMaxKeys;
  static constexpr int kMaxUnison = StringKeySpec::kMaxUnison;
  static constexpr int kInterior = 2;  // hammer port, pickup port

  /// The first invalid field ("keys", "fs", "segment", "high_band", "board", "damper" for a key
  /// with a damper (StringKey's alone takes one), or a key's own field name from
  /// StringKey::invalid_field, "output_gain", "max_participants", "board_ranges"), or nullptr.
  static const char* invalid_field(const KeyChordSpec& spec, const BoardDescription& board) noexcept {
    if (spec.keys < 1 || spec.keys > kMaxKeys) return "keys";
    if (invalid_board_field(board, spec.fs) != nullptr) return "board";
    for (int k = 0; k < spec.keys; ++k) {
      if (!(spec.key[k].fs == spec.fs)) return "fs";
      if (const char* f = StringKey<T>::invalid_field(spec.key[k])) return f;
      if (spec.key[k].damper.has_damper) return "damper";  // StringKey's damper only (the piano's: A5)
      const int seg = segment_of(spec, k, board);
      if (seg < 0 || seg >= board.segments) return "segment";
    }
    if (spec.high_band) {
      HighBandElement e[2 * ModalBank<T>::kMaxPorts];
      if (default_high_band(board, spec.fs, e, spec.high_band_rules) == 0) return "high_band";
    }
    if (!(std::fabs(spec.output_gain) <= StringKeySpec::kMaxOutputGain)) return "output_gain";
    if (spec.max_participants < 0 || spec.max_participants > rt::JobPlan::kMaxParticipants)
      return "max_participants";
    if (!spec.board_ranges.valid()) return "board_ranges";
    return nullptr;
  }

  static std::size_t required_bytes(const KeyChordSpec& spec, const BoardDescription& board) noexcept {
    if (invalid_field(spec, board) != nullptr) return 0;
    HighBandElement e[2 * ModalBank<T>::kMaxPorts];
    const int ne = spec.high_band ? default_high_band(board, spec.fs, e, spec.high_band_rules) : 0;
    std::size_t b =
        TwoAxisBridge<T>::required_bytes(board, ne) + Cluster<T>::required_bytes(capacity(spec, board));
    for (int k = 0; k < spec.keys; ++k) {
      const StringKeySpec& ks = spec.key[k];
      b += ModalBank<T>::required_bytes(1, 1);
      int modes = 0;
      for (int i = 0; i < ks.unison; ++i)
        for (int pol = 0; pol < 2; ++pol) {
          const int n = StringKey<T>::bank_modes(ks, i, pol);
          b += CBString<T>::required_bytes(n, kInterior);
          modes += n;
        }
      if (ks.substeps > 0)
        b += Cluster<T>::required_bytes(fast_capacity(ks.unison)) +
             SubstepGroup<T>::required_bytes(modes, ks.substeps);
      b += 4 * Arena::kAlign;
    }
    return b + 4 * Arena::kAlign;
  }
  /// On the board stand-in `standin`, built in the same arena.
  static std::size_t required_bytes(const KeyChordSpec& spec,
                                    const BoardStandinSpec& standin = default_board_standin()) noexcept {
    const std::size_t board = StandinBoard::required_bytes(standin);
    if (board == 0) return 0;
    HeapArena arena(board);
    StandinBoard sb;
    if (sb.init(arena, standin) != Status::ok) return 0;
    const std::size_t rest = required_bytes(spec, sb.description());
    return rest == 0 ? 0 : board + rest + Arena::kAlign;
  }

  KeyChord() = default;
  /// Quiesces the executor bound to the chord's cluster, if any (Cluster::quiesce), before any of the
  /// chord goes: no worker is then inside a job function that reads it. Off the audio thread.
  ~KeyChord() { cluster_.quiesce(); }

  /// Build the chord on the board stand-in `standin`, built in the same arena first. Off the audio
  /// thread. invalid_argument, touching nothing, for a stand-in that cannot be generated (StandinBoard::
  /// required_bytes is 0): a chord built before stays as it was, its executor bound. Otherwise an executor
  /// bound to the chord's cluster is unbound first (Cluster::unbind_executor, which quiesces it: the
  /// stand-in and the keys' parts are carved again before the cluster's init()): bind again after it. An
  /// arena too small (out_of_memory), or a chord spec refused on the generated board (invalid_argument),
  /// leaves the chord not ready(), and unbound.
  Status init(Arena& arena, const KeyChordSpec& spec,
              const BoardStandinSpec& standin = default_board_standin()) noexcept {
    if (StandinBoard::required_bytes(standin) == 0) return Status::invalid_argument;
    cluster_.unbind_executor();  // cluster_job.hpp's "Who quiesces": before any part is carved again
    jobs_ = {};                  // the binding's cap and last refusal go with it
    ready_ = false;
    if (Status s = standin_.init(arena, standin); s != Status::ok) return s;
    return init(arena, spec, standin_.description());
  }

  /// Build the chord on board d. Off the audio thread. invalid_argument, touching nothing, for a spec
  /// invalid_field() names a field of; otherwise a bound executor is unbound first, as above.
  Status init(Arena& arena, const KeyChordSpec& spec, const BoardDescription& board) noexcept {
    if (invalid_field(spec, board) != nullptr) return Status::invalid_argument;
    cluster_.unbind_executor();  // before the board and the keys' parts are carved again
    jobs_ = {};                  // the binding's cap and last refusal go with it
    ready_ = false;
    spec_ = spec;
    max_balance_error_ = 0.0;
    prev_gross_ = 0.0;
    HighBandElement elements[2 * ModalBank<T>::kMaxPorts];
    const int ne = spec.high_band ? default_high_band(board, spec.fs, elements, spec.high_band_rules) : 0;
    if (Status s = board_.init(arena, board, spec.fs,
                               std::span<const HighBandElement>(elements, static_cast<std::size_t>(ne)));
        s != Status::ok)
      return s;
    if (Status s = cluster_.init(arena, capacity(spec, board), spec.fs); s != Status::ok) return s;
    ib_ = cluster_.add_bank(&board_.board());
    if (ib_ < 0) return Status::out_of_memory;  // no string may hang on "no host" unseen; capacity() has room
    for (int k = 0; k < spec.keys; ++k)
      if (Status s = build_key(arena, k, board); s != Status::ok) return s;
    if (Status s = ask_board_ranges(cluster_, ib_, spec.board_ranges); s != Status::ok) return s;
    if (Status s = cluster_.prepare(); s != Status::ok) return s;
    for (int k = 0; k < spec.keys; ++k)
      for (int i = 0; i < spec.key[k].unison; ++i)
        contact_cluster(k).set_contact_compression(contacts_[k][i], -spec.key[k].hammer.catch_distance_m);
    ready_ = true;
    return Status::ok;
  }

  /// Throw key k's hammer at speed v [m/s], as StringKey::strike. Audio thread.
  bool strike(int k, double speed_mps) noexcept BDSM_NONBLOCKING {
    if (!ready_ || k < 0 || k >= spec_.keys || !(speed_mps > 0.0 && speed_mps <= HammerSpec::kMaxSpeedMps))
      return false;
    Cluster<T>& cc = contact_cluster(k);
    const double gap = 2.0 * speed_mps / spec_.fs;
    double dmax = -std::numeric_limits<double>::infinity();
    for (int i = 0; i < spec_.key[k].unison; ++i)
      dmax = std::fmax(dmax, cc.contact_state(contacts_[k][i]).compression);
    for (int i = 0; i < spec_.key[k].unison; ++i) {
      const double d = cc.contact_state(contacts_[k][i]).compression;
      cc.set_contact_compression(contacts_[k][i], d - dmax - gap);
    }
    hammers_[k].set_state(0, 0.0, speed_mps);
    caught_[k] = false;
    return true;
  }
  bool strike_velocity(int k, double midi_velocity) noexcept BDSM_NONBLOCKING {
    return k >= 0 && k < spec_.keys && strike(k, spec_.key[k].hammer.speed_for_velocity(midi_velocity));
  }

  /// Render n samples of the board's volume velocity (or segment 0's vertical velocity on a
  /// board without volume weights) times output_gain into out (nullable). With Audit, each
  /// step's balance is tracked (max_balance_error).
  ///
  /// Per sample: the energy before the step (with Audit: sample_energy), the cluster's step, every
  /// key's catch in key order (catch_hammers), then the output and the balance (end_sample). obs
  /// (nullable; the default NoSampleObserver sees nothing, at no cost) sees each sample
  /// (assembly_process.hpp): begin_sample(k, Audit) before its step, stepped(k, Audit) after its catch (an
  /// observer that has it), end_sample(k, Audit, y) after its balance, y the output in double before its
  /// cast (one value; computed for an observer even where out is null). A chord that is not ready() renders
  /// silence into out and calls no observer. Real-time safe; on the audio thread, or on the participant that
  /// steps the chord whole in a job of several clusters (join_whole).
  ///
  /// Through jobs: with an executor bound to the chord (bind_executor), the samples run as the
  /// cluster's jobs (run_jobs: each to the next control tick at most), the same per-sample work in
  /// the job's hooks (JobHooks), with the same bits; the caller opens the executor's block around the
  /// call. A job refused runs nothing, and the rest of the call runs serially (last_job_status()).
  template <bool Audit = false, class Observer = NoSampleObserver>
  void process(float* out, int n, Observer* obs = nullptr) noexcept BDSM_NONBLOCKING {
    if (!ready_) {
      if (out != nullptr)
        for (int i = 0; i < n; ++i) out[i] = 0.0f;
      return;
    }
    int s = 0;
    if (cluster_.executor_bound_with(&hooks_)) {
      hooks_.out = out;
      hooks_.obs = SampleObserverRef::of(obs);
      s = run_jobs<Audit>(cluster_, hooks_, n, jobs_);
    }
    for (; s < n; ++s) {
      [[maybe_unused]] const double e0 = sample_energy<Audit>();
      observe_begin(obs, s, Audit);
      cluster_.template step<Audit>();
      const double caught = catch_hammers();
      observe_stepped(obs, s, Audit);
      end_sample<Audit>(out, s, e0, caught, obs);
    }
  }

  // -- The job path: the chord's process() through its cluster's jobs ---------------------------------------
  // Off the audio thread: bind_executor, unbind_executor. Between process() calls: set_job_participants.
  // assembly_process.hpp's "Through jobs" says what a job of the chord runs.

  /// Bind `executor` to the chord's cluster (Cluster::bind_executor) with the chord's hooks: process()
  /// then runs its samples as the cluster's jobs on it, each job with the executor's max_participants()
  /// at most (set_job_participants). Refused, changing nothing: not_ready if the chord is not ready();
  /// otherwise as Cluster::bind_executor refuses (an executor above KeyChordSpec::max_participants,
  /// SerialSync on more than one participant, a cluster not initialized). init() unbinds: bind again
  /// after it. The executor must outlive the binding (unbind_executor, init(), or the chord's end).
  /// Off the audio thread (it quiesces the executor bound before).
  template <rt::WaitPolicy Wait>
  Status bind_executor(rt::Executor& executor) noexcept {
    if (!ready_) return Status::not_ready;
    return bind_assembly<Wait>(cluster_, executor, &hooks_, jobs_);
  }
  /// Forget the binding (Cluster::unbind_executor, after the executor's quiesce): process() steps
  /// serially again. Off the audio thread.
  void unbind_executor() noexcept { cluster_.unbind_executor(); }
  /// process() runs through jobs: an executor is bound to the chord's cluster with the chord's hooks.
  [[nodiscard]] bool executor_bound() const noexcept { return cluster_.executor_bound_with(&hooks_); }
  /// Each job's participant cap, 1 .. the bound executor's max_participants() (bind_executor sets the
  /// maximum): ok; invalid_argument outside that range and not_ready unbound, changing nothing. Between
  /// process() calls; real-time safe. It changes no bit, only how many share the work.
  Status set_job_participants(int participants) noexcept BDSM_NONBLOCKING {
    return set_assembly_participants(jobs_, executor_bound(), participants);
  }
  /// Each job's participant cap (set_job_participants).
  [[nodiscard]] int job_participants() const noexcept { return jobs_.participants; }
  /// The last process() call through jobs: ok, or the status of the job it had refused (Cluster::
  /// run_job's), after which it stepped the rest of the call serially.
  [[nodiscard]] Status last_job_status() const noexcept { return jobs_.status; }

  // -- In a job of several clusters (multi_cluster_job.hpp) ------------------------------------------------
  // Off the audio thread: join, join_whole. On it, between that job's jobs: open_job. assembly_process.hpp's
  // "In a job of several clusters" says what each kind runs.

  /// The objects join and join_whole declare to a job (MultiClusterJob::Capacity::objects): the bridge.
  static constexpr int kJobObjects = 1;
  /// List the chord's cluster in `job` as stepped per sample, with the chord's hooks (MultiClusterJob::
  /// add_cluster). Its index there, or -1: a chord not ready(), and as add_cluster refuses. The job's samples
  /// go nowhere until the first open_job. The chord must outlive its membership; init(), unbind_executor()
  /// and the chord's end dissolve the job.
  int join(MultiClusterJob<T>& job) noexcept {
    const void* const holds[kJobObjects] = {&board_};
    const int index = ready_ ? job.add_cluster(cluster_, &hooks_, holds) : -1;
    if (index >= 0) open_job(nullptr);  // the buffers of the last process() call through jobs may be gone
    return index;
  }
  /// List it in `job` as stepped whole by `unit`, the caller's, whose run<Audit>(n) calls process<Audit> for
  /// the job's n samples (MultiClusterJob::add_whole). False: a chord not ready(), and as add_whole refuses.
  template <WholeJobUnit Unit>
  bool join_whole(MultiClusterJob<T>& job, Unit* unit) noexcept {
    const void* const holds[kJobObjects] = {&board_};
    return ready_ && job.add_whole(cluster_, unit, holds);
  }
  /// The chord is stepped per sample in a job of several clusters (join()).
  [[nodiscard]] bool joined() const noexcept { return cluster_.joined_with(&hooks_); }
  /// The output and the observer of the next jobs of the job the chord has joined, as process()'s arguments
  /// of those names, index 0 the job's first sample: call it before each run_job whose samples go somewhere
  /// new. The observer sees the job's samples from the participant that drives the chord. Real-time safe.
  template <class Observer = NoSampleObserver>
  void open_job(float* out, Observer* obs = nullptr) noexcept BDSM_NONBLOCKING {
    hooks_.out = out;
    hooks_.obs = SampleObserverRef::of(obs);
    hooks_.base = 0;
  }

  // ---------------------------------------------------------------- queries
  // The parts these return (the clusters, the strings, the board, ...) are those of a chord that is ready():
  // after an init() that failed they may still stand on what the last one carved.

  [[nodiscard]] bool ready() const noexcept { return ready_; }
  [[nodiscard]] const KeyChordSpec& spec() const noexcept { return spec_; }
  /// The cluster's stored energy (the board, its elements, the strings, the hammers) [J] (0 when not
  /// ready()).
  [[nodiscard]] double energy() const noexcept { return ready_ ? cluster_.energy() : 0.0; }
  [[nodiscard]] double max_balance_error() const noexcept { return max_balance_error_; }
  [[nodiscard]] std::uint64_t newton_failures() const noexcept { return cluster_.newton_failures(); }
  [[nodiscard]] const Cluster<T>& cluster() const noexcept { return cluster_; }
  [[nodiscard]] Cluster<T>& cluster() noexcept { return cluster_; }
  [[nodiscard]] const TwoAxisBridge<T>& bridge() const noexcept { return board_; }
  /// The cluster of key k's hammer and contacts (its fast cluster when sub-stepped, which is
  /// cluster()'s: its configuration calls, prepare() and host update service refuse, its known
  /// efforts act in every sub-step; Cluster::add_substep_group).
  [[nodiscard]] Cluster<T>& contact_cluster(int k) noexcept {
    return spec_.key[k].substeps > 0 ? fast_[k] : cluster_;
  }
  [[nodiscard]] const Cluster<T>& contact_cluster(int k) const noexcept {
    return spec_.key[k].substeps > 0 ? fast_[k] : cluster_;
  }
  [[nodiscard]] int contact_id(int k, int i) const noexcept { return contacts_[k][i]; }
  /// Key k's sub-stepped group (spec().key[k].substeps > 0).
  [[nodiscard]] const SubstepGroup<T>& group(int k) const noexcept { return groups_[k]; }
  [[nodiscard]] int segment(int k) const noexcept { return segments_[k]; }

 private:
  friend struct ClusterTestAccess;

  static int segment_of(const KeyChordSpec& spec, int k, const BoardDescription& d) noexcept {
    return spec.segment[k] >= 0 ? spec.segment[k] : board_segment_of_note(d, spec.key[k].midi_note);
  }

  static Cluster<T>::Capacity capacity(const KeyChordSpec& spec, const BoardDescription& board) noexcept {
    typename Cluster<T>::Capacity cap;
    cap.banks = 1;
    cap.strings = 0;
    cap.ports = 0;
    cap.junctions = 0;
    cap.contacts = 0;
    cap.terms = 0;
    cap.host_ports = 2 * ModalBank<T>::kMaxPorts;
    cap.wide_ports = wide_ports(board);
    cap.substep_groups = 0;
    cap.max_participants = spec.max_participants;
    add_range_room(cap, spec.board_ranges);
    for (int k = 0; k < spec.keys; ++k) {
      const int u = spec.key[k].unison;
      cap.strings += 2 * u;
      if (spec.key[k].substeps > 0) {
        ++cap.substep_groups;
      } else {
        ++cap.banks;
        cap.ports += 1 + 2 * u;
        cap.contacts += u;
        cap.terms += 3 * u;
      }
    }
    if (spec.string_units && spec.max_participants > 0) cap.string_units = cap.strings;
    return cap;
  }
  static Cluster<T>::Capacity fast_capacity(int unison) noexcept {
    typename Cluster<T>::Capacity cap;
    cap.banks = 1;
    cap.strings = 2 * unison;
    cap.ports = 1 + 2 * unison;
    cap.junctions = 0;
    cap.contacts = unison;
    cap.terms = 3 * unison;
    cap.host_ports = 0;
    return cap;
  }

  Status build_key(Arena& arena, int k, const BoardDescription& board) noexcept {
    const StringKeySpec& ks = spec_.key[k];
    const double fs = spec_.fs;
    const int K = ks.substeps;
    const double fs_fast = K > 0 ? K * fs : fs;
    segments_[k] = segment_of(spec_, k, board);
    caught_[k] = false;
    ModalBank<T>& hammer = hammers_[k];
    if (Status s = hammer.init(arena, 1, 1, fs_fast); s != Status::ok) return s;
    ModeCoeffs hc;
    if (const Status s = design_rigid_body(ks.hammer.mass_kg, fs_fast, hc); s != Status::ok) return s;
    hammer.set_mode(0, hc);
    hammer.set_weight(0, 0, 1.0);
    hammer.prepare();
    const double pos[kInterior] = {ks.hammer.strike_position, ks.pickup_position};
    int modes = 0;
    for (int i = 0; i < ks.unison; ++i)
      for (int pol = 0; pol < 2; ++pol) {
        const StringPhysics sp = StringKey<T>::polarized(ks, i, pol);
        CBString<T>& str = strings_[k][2 * i + pol];
        if (Status s = str.init(arena, StringKey<T>::bank_modes(ks, i, pol), kInterior, fs_fast);
            s != Status::ok)
          return s;
        if (Status s = configure_cb_string(str, sp, pos, fs); s != Status::ok) return s;
        if (ks.hammer.width_m > 0.0)
          if (Status s = set_span_port(str, sp, 0, ks.hammer.strike_position, ks.hammer.width_m);
              s != Status::ok)
            return s;
        modes += str.bank().modes();
      }
    Cluster<T>& cc = K > 0 ? fast_[k] : cluster_;
    if (K > 0) {
      if (Status s = fast_[k].init(arena, fast_capacity(ks.unison), fs_fast); s != Status::ok) return s;
      if (Status s = groups_[k].init(arena, &fast_[k], K, modes); s != Status::ok) return s;
    }
    const int ih = cc.add_bank(&hammer);
    const int ph = cc.bank_port(ih, 0);
    const int gi = K > 0 ? cluster_.add_substep_group(&groups_[k]) : -1;
    const int seg = segments_[k];
    for (int i = 0; i < ks.unison; ++i) {
      int sv = -1, sh = -1;
      if (K > 0) {
        sv = fast_[k].add_string(&strings_[k][2 * i]);
        sh = fast_[k].add_string(&strings_[k][2 * i + 1]);
        if (sv < 0 || sh < 0 ||
            cluster_.add_substep_string(gi, sv, ib_, board_.vertical_port(seg), 1.0) < 0 ||
            cluster_.add_substep_string(gi, sh, ib_, board_.horizontal_port(seg), 1.0) < 0)
          return Status::out_of_memory;
      } else if (!board_.attach(cluster_, ib_, seg, &strings_[k][2 * i], &strings_[k][2 * i + 1], sv, sh)) {
        return Status::out_of_memory;
      } else if (spec_.string_units && spec_.max_participants > 0) {  // both strings units of the jobs
        for (const int s : {sv, sh})
          if (Status st = cluster_.set_string_units(s, true); st != Status::ok) return st;
      }
      Term row[3];
      TwoAxisBridge<T>::hammer_row(ph, cc.string_port(sv, 0), cc.string_port(sh, 0),
                                   ks.hammer.horizontal_fraction, row);
      contacts_[k][i] = cc.add_contact(row, ks.hammer.felt_law());
      if (contacts_[k][i] < 0) return Status::out_of_memory;
    }
    return Status::ok;
  }

  // -- The per-sample work around the cluster's step --------------------------------------------------------
  // process() runs, per sample: sample_energy (with Audit), the cluster's step, catch_hammers, then
  // end_sample (the output and the balance). Each is a function so that every caller runs the same
  // statements in the same order; real-time safe, allocating nothing. They run where the chord is stepped:
  // the audio thread, or in a job of several clusters the participant that claimed it.

  /// The stored energy before the sample's step [J], which the audited balance needs: the cluster's
  /// energy() (its banks, strings, groups, junctions and contacts) with Audit, 0 without (not read).
  template <bool Audit>
  [[nodiscard]] double sample_energy() const noexcept BDSM_NONBLOCKING {
    if constexpr (Audit) {
      return cluster_.energy();
    } else {
      return 0.0;
    }
  }

  /// The catch after the step: every key's backcheck (catch_hammer) in key order. Returns the kinetic
  /// energy of the hammers caught this sample [J], summed in key order, which the balance books as
  /// dissipated.
  [[nodiscard]] double catch_hammers() noexcept BDSM_NONBLOCKING {
    double caught = 0.0;
    for (int k = 0; k < spec_.keys; ++k) catch_hammer(k, caught);
    return caught;
  }

  /// The sample's output in double, before its cast to float: the board's volume velocity [m^3/s]
  /// (segment 0's vertical velocity [m/s] on a board without volume weights) times output_gain.
  /// Reads the board's end-of-step state; changes nothing.
  [[nodiscard]] double output() const noexcept BDSM_NONBLOCKING {
    const double v =
        board_.volume_velocity_available() ? board_.volume_velocity() : board_.board().flow_end(0);
    return spec_.output_gain * v;
  }

  /// The audited balance of the sample just stepped (process<true>): the error of E+ - E = ext_work -
  /// dissipated - caught, relative to the step's scale max(E, E+, |ext_work| + dissipated + caught,
  /// this and the last sample's gross work, 1e-30), into max_balance_error_; the gross work carried
  /// to the next sample (prev_gross_). e0 is sample_energy<true>(), caught catch_hammers()'s.
  void balance(double e0, double caught) noexcept BDSM_NONBLOCKING {
    const double e1 = cluster_.energy();
    const ClusterAudit& au = cluster_.last_audit();
    const double err = (e1 - e0) - (au.ext_work - au.dissipated - caught);
    const double denom =
        std::fmax(std::fmax(std::fmax(e0, e1), std::fabs(au.ext_work) + au.dissipated + caught),
                  std::fmax(std::fmax(au.gross_work, prev_gross_), 1e-30));
    prev_gross_ = au.gross_work;
    max_balance_error_ = std::fmax(max_balance_error_, std::fabs(err) / denom);
  }

  /// The sample's work after its step and catch: the output (computed where out is not null or obs
  /// observes) cast into out[k], with Audit the balance (e0 and caught as balance() takes them), then
  /// obs->end_sample(k, Audit, {output}). The order is process()'s: the output before the balance,
  /// which reads no output.
  template <bool Audit, class Observer>
  void end_sample(float* out, int k, [[maybe_unused]] double e0, [[maybe_unused]] double caught,
                  Observer* obs) noexcept BDSM_NONBLOCKING {
    const bool observed = observing(obs);
    double y = 0.0;
    if (out != nullptr || observed) {
      y = output();
      if (out != nullptr) out[k] = static_cast<float>(y);
    }
    if constexpr (Audit) balance(e0, caught);
    if (observed) obs->end_sample(k, Audit, std::span<const double>(&y, 1));
  }

  /// The chord's hooks in its cluster's job (Cluster::bind_executor's Hooks; cluster_job.hpp calls
  /// them on the driver around each sample): the serial loop's per-sample work, around the job's
  /// sample instead of step(). process() sets the call's output, observer and (run_jobs) the job's
  /// first sample's index in the call, or open_job a job's of several clusters; the energy before the step
  /// and the caught energy pass from one hook to the next as the loop's locals do.
  struct JobHooks {
    KeyChord* chord = nullptr;  ///< the chord (set where the chord is made)
    float* out = nullptr;       ///< the process() call's output, or null
    int base = 0;               ///< the call's index of the running job's first sample
    SampleObserverRef obs{};    ///< the call's observer, or none
    double e0 = 0.0;            ///< the sample's energy before its step (with Audit)
    double caught = 0.0;        ///< the energy the sample's catch booked

    /// Before the sample (before its host update and clock): the audit's energy, the observer's begin.
    template <bool Audit>
    void at_sample_begin(int sample) noexcept BDSM_NONBLOCKING {
      e0 = chord->template sample_energy<Audit>();
      observe_begin(&obs, base + sample, Audit);
    }
    /// After the sample's commit and tick: every key's catch, in key order.
    template <bool Audit>
    void after_tail(int /*sample*/) noexcept BDSM_NONBLOCKING {
      caught = chord->catch_hammers();
    }
    /// Then the observer's stepped, the output, the balance and the observer's end (end_sample).
    template <bool Audit>
    void at_sample_end(int sample) noexcept BDSM_NONBLOCKING {
      obs.stepped(base + sample, Audit);
      chord->template end_sample<Audit>(out, base + sample, e0, caught, &obs);
    }
  };

  // The backcheck of key k (StringKey's): the hammer's kinetic energy is booked as dissipated.
  void catch_hammer(int k, double& dissipated) noexcept BDSM_NONBLOCKING {
    if (caught_[k]) return;
    const double v = hammers_[k].velocity(0);
    if (v >= 0.0) return;
    const Cluster<T>& cc = contact_cluster(k);
    for (int i = 0; i < spec_.key[k].unison; ++i)
      if (cc.contact_state(contacts_[k][i]).compression > -spec_.key[k].hammer.catch_distance_m) return;
    dissipated += 0.5 * spec_.key[k].hammer.mass_kg * v * v;
    hammers_[k].set_state(0, 0.0, 0.0);
    caught_[k] = true;
  }

  KeyChordSpec spec_;
  StandinBoard standin_;
  TwoAxisBridge<T> board_;
  Cluster<T> cluster_;
  ModalBank<T> hammers_[kMaxKeys];
  CBString<T> strings_[kMaxKeys][2 * kMaxUnison];
  Cluster<T> fast_[kMaxKeys];
  SubstepGroup<T> groups_[kMaxKeys];
  int contacts_[kMaxKeys][kMaxUnison] = {};
  int segments_[kMaxKeys] = {};
  bool caught_[kMaxKeys] = {};
  int ib_ = -1;
  bool ready_ = false;
  double max_balance_error_ = 0.0;
  double prev_gross_ = 0.0;
  JobHooks hooks_{this};  ///< the chord's hooks in its cluster's jobs (bind_executor binds them)
  AssemblyJobs jobs_;     ///< each job's cap and the last refusal (bind_executor, set_job_participants)
};

}  // namespace bdsm
