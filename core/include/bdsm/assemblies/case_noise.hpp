#pragma once
// CaseNoise: the case bank struck by the action (ADR-0002 step I7, gap B20; DESIGN.md "Case and
// action noise": key bottoming, hammer return and pedal mechanics are Hunt-Crossley impacts into
// the case, scaled by velocity; physics, not samples). No rim coupling (ADR-0002 question 7).
//
// An impact is a rigid impactor (mass m, speed u toward the case) on a Hunt-Crossley felt
// (contact.hpp) against a point of the case bank (case_bank.hpp): two neighbouring ports
// interpolated by the key's place along the keyboard, or the lyre port. Kinds:
//   key bottoming  the key, wippen and finger at the key front (a placeholder mass) land on the
//                  keybed punching at the key speed, hammer speed / action_ratio (spec map B20:
//                  a ratio of about 5);
//   hammer return  the hammer that StringKey's backcheck catches today (catch_hammer books its
//                  kinetic energy as dissipated) lands on the action rail's felt with the
//                  caller's mass and speed, so that energy goes into the case instead;
//   pedal          a pedal lands on its down stop (press) or its up stop (release) on the lyre.
// The impactor starts two samples of travel from the felt (as StringKey::strike), so the first
// contact step starts at zero force. Once the felt is open again and the impactor is not
// approaching, it is caught: its remaining kinetic energy is booked as dissipated (the finger,
// the backcheck or the foot holds it), as the M2 backcheck does.
//
// Per step (ADR-0001 5.3-5.4: the cluster's scheme for one bank and rigid impactors):
//   1. the case's free pass; per impact the point's flows s_now, s_free and the free compression
//      increment ddf = T u - (T/2)(s_now + s_free);
//   2. forces F >= 0 with F_i = Phi_i(d_i, d_i + ddf_i - (T/2) sum_j B_ij F_j), where
//      B_ij = delta_ij T / m_i + c_i^T Y0 c_j and c_i holds the point's port coefficients;
//   3. the case takes the efforts e = sum_i c_i F_i; each impactor u+ = u - (T / m) F; each
//      compression advances with the actual flows, d+ = d + (T/2)((u + u+) - (s_now + s_end)).
// Energy: an impactor loses F T ubar, the case gains F T sbar (its port work), the felt stores and
// dissipates the difference F (d+ - d). The books close exactly where every law is met, so the
// per-step audit also tests the solve's residual, as the cluster's does.
//
// Solve: a lone contact takes the safeguarded scalar Newton (solve_contact), retried as the
// cluster retries a lone contact. Several (a chord): scalar updates for the contacts whose warm
// start is poor, then a joint Newton with backtracking on sum G^2, judged on the joint residual
// G_c = F_c - Phi_c(x_c(F)) with the cluster's tolerance, and Gauss-Seidel sweeps of scalar
// solves if it stalls (each sweep is an exact coordinate step of a strictly convex problem, so
// the sweeps converge). An impact in flight whose free motion cannot close joins the solve only
// if the others' forces would close it. A step that misses counts in solver_failures().
//
// Timing (the engine's rules, engine.hpp): an event pushed with offset k takes effect before
// sample k of the next process() block; events at one sample apply in push order; an event with
// an offset >= n takes effect after the block's last sample, at the start of the next block
// before that block's own events; a negative offset counts as 0. A block of n <= 0 renders
// nothing: every queued event is past it, so it takes effect at the next block's start, which is
// sample_time() (where the engine applies such a block's events). The case bank's sleep decision
// runs after every kControlPeriod-th sample of the absolute count. The output therefore does not
// depend on how the stream is split into blocks, empty blocks included.
//
// Output: per mic the case's pressure [Pa] (case_bank.hpp), before the distance delay r_m / c,
// which the piano builder applies when it mixes the case into the board's mics.
//
// Sleep (B23): the case bank sleeps once its energy has stayed below case_sleep_energy() for
// sleep_hold_s with no effort on its ports; from then on every mic stays at or below
// sleep_bound_dbfs at output_scale_fs_per_pa, the largest gain from pascals to full scale the
// output path may apply (the piano builder sets it from its mic and case-level gains). With no
// impact in flight and the bank asleep, process() writes zeros and does nothing else.
//
// Real time: init() takes everything from the arena; the events, process() and reset() are
// BDSM_NONBLOCKING and allocate nothing.

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>

#include "bdsm/assemblies/board_standin.hpp"
#include "bdsm/assemblies/case_bank.hpp"
#include "bdsm/config.hpp"
#include "bdsm/fp.hpp"
#include "bdsm/junctions/contact.hpp"
#include "bdsm/la/dense.hpp"
#include "bdsm/resonators/modal_bank.hpp"
#include "bdsm/rt/arena.hpp"

namespace bdsm {

/// A Hunt-Crossley felt from its force at 1 mm (ContactLaw::from_reference).
struct FeltSpec {
  double force_1mm_n = 4000.0;
  double alpha = 2.5;
  double lambda_s_m = 0.5;  ///< c / k [s/m]
  [[nodiscard]] ContactLaw law() const noexcept {
    return ContactLaw::from_reference(force_1mm_n, 1e-3, alpha, lambda_s_m);
  }
};

struct ImpactorSpec {
  double mass_kg = 0.06;
  FeltSpec felt;
};

struct PedalImpactorSpec {
  ImpactorSpec impactor;
  /// Coefficient of the pedal's contact row on the lyre port: + at the down stop (press), - at
  /// the up stop (release).
  double lyre_weight = 1.0;
};

enum class CaseImpactKind : std::uint8_t { key_bottom, hammer_return, pedal_press, pedal_release };

struct CaseNoiseSpec {
  static constexpr int kMaxPedals = 8;
  static constexpr int kMaxSlots = 64;
  static constexpr int kMaxEvents = 1024;
  static constexpr double kMaxSpeedMps = 100.0;  ///< as HammerSpec::kMaxSpeedMps
  static constexpr double kMaxMassKg = 100.0;
  static constexpr double kMaxFsHz = 1.0e6;

  double fs = 48000.0;
  CaseBankSpec bank;
  /// Key bottoming: the key, the wippen and the finger at the key front (an effective mass) on
  /// the keybed punching. Placeholders; a progressive felt (alpha 3) so the thump's spectrum,
  /// not only its level, follows the velocity (B20's 20 dB from velocity 20 to 120).
  ImpactorSpec key = {0.06, {2000.0, 3.0, 0.3}};
  /// Hammer speed over key speed at bottoming (spec map B20: about 5).
  double action_ratio = 5.0;
  /// Hammer return: the felt of the backcheck and the rest rail (the hammer's mass is the
  /// caller's). A placeholder, lossy as a backcheck is.
  FeltSpec rail_felt = {600.0, 2.2, 1.0};
  int pedal_count = 3;
  /// Left (una corda), middle (sostenuto), right (damper): pedal, rods and what they move as
  /// effective masses at the pedal, on felt stops. Placeholders.
  PedalImpactorSpec pedals[kMaxPedals] = {
      {{0.8, {3000.0, 2.5, 0.5}}, 0.8}, {{0.3, {3000.0, 2.5, 0.5}}, 1.0}, {{0.5, {3000.0, 2.5, 0.5}}, 1.2}};
  int slots = 24;  ///< impacts in flight at once; one more steals the oldest
  int event_capacity = 128;
  /// The largest gain from mic pressure [Pa] to full scale that the output may apply (B23's
  /// bound is kept at this gain). A placeholder: 0 dBFS = 1 Pa (94 dB SPL).
  double output_scale_fs_per_pa = 1.0;
  double sleep_bound_dbfs = -110.0;
  double sleep_hold_s = 0.05;

  /// Key speed at bottoming for a hammer throw speed (B20).
  [[nodiscard]] double key_speed_for_hammer(double hammer_speed_mps) const noexcept {
    return hammer_speed_mps / action_ratio;
  }
};

/// Per-sample telemetry (each nullable, length n).
struct CaseTelemetry {
  float* force = nullptr;           ///< sum of the impacts' contact forces in the step [N]
  double* energy = nullptr;         ///< energy() after the step [J]
  double* balance_error = nullptr;  ///< the step's relative balance error (process<true> only)
};

/// Energy books since init() or reset(), kept by process<true>.
struct CaseBooks {
  double injected = 0.0;            ///< impactors' kinetic energy at their start [J]
  double case_dissipated = 0.0;     ///< the case modes' damping
  double contact_dissipated = 0.0;  ///< the felts, as their laws book it at the actual motion
  double caught = 0.0;              ///< kinetic energy of impactors caught after their rebound
  double stolen = 0.0;              ///< energy of impacts in flight that new ones replaced
  double slept = 0.0;               ///< energy the case discarded when it went to sleep
  /// Smallest per-contact F (d+ - d) - (V(d+) - V(d)) of any step: the actual dissipation, >= 0
  /// up to the solve's residual for passive felts.
  double contact_actual_min = 0.0;
  double max_balance_error = 0.0;  ///< largest per-step relative balance error

  [[nodiscard]] double out() const noexcept {
    return case_dissipated + contact_dissipated + caught + stolen + slept;
  }
};

template <class T>
class CaseNoise {
 public:
  static constexpr int kMaxMics = CaseBankSpec::kMaxMics;
  static constexpr double kRelTol = 1e-9;  ///< DESIGN.md: relative tolerance 1e-9
  static constexpr int kScalarIterations = 6;
  static constexpr int kRetryIterations = 12;  ///< as Cluster's, for a lone contact that misses
  static constexpr double kWarmTol = 1e-3;     ///< warm-start residual that asks for a scalar update
  static constexpr int kJointIterations = 16;
  static constexpr int kBacktracks = 4;
  static constexpr int kSweeps = 64;

  CaseNoise() noexcept = default;
  CaseNoise(const CaseNoise&) = delete;
  CaseNoise& operator=(const CaseNoise&) = delete;

  /// The first field of spec that init() rejects, or nullptr when it is valid. Off the audio
  /// thread.
  static const char* invalid_field(const CaseNoiseSpec& spec) noexcept {
    if (!(spec.fs > 0.0 && spec.fs <= CaseNoiseSpec::kMaxFsHz)) return "fs";
    if (validate(spec.bank) != Status::ok) return "bank";
    if (!(spec.bank.max_freq_hz < 0.45 * spec.fs)) return "fs";  // every mode well below Nyquist
    if (!impactor_ok(spec.key)) return "key";
    if (!(std::isfinite(spec.action_ratio) && spec.action_ratio > 0.0)) return "action_ratio";
    if (!spec.rail_felt.law().valid()) return "rail_felt";
    if (spec.pedal_count < 0 || spec.pedal_count > CaseNoiseSpec::kMaxPedals) return "pedal_count";
    for (int p = 0; p < spec.pedal_count; ++p) {
      const PedalImpactorSpec& ps = spec.pedals[p];
      if (!impactor_ok(ps.impactor) || !std::isfinite(ps.lyre_weight) || ps.lyre_weight == 0.0)
        return "pedals";
    }
    if (spec.slots < 1 || spec.slots > CaseNoiseSpec::kMaxSlots) return "slots";
    if (spec.event_capacity < 1 || spec.event_capacity > CaseNoiseSpec::kMaxEvents) return "event_capacity";
    if (!(std::isfinite(spec.output_scale_fs_per_pa) && spec.output_scale_fs_per_pa > 0.0))
      return "output_scale_fs_per_pa";
    if (!(std::isfinite(spec.sleep_bound_dbfs) && spec.sleep_bound_dbfs <= 0.0)) return "sleep_bound_dbfs";
    if (!(spec.sleep_hold_s >= 0.0 && spec.sleep_hold_s <= ModalBank<T>::kMaxHoldS)) return "sleep_hold_s";
    return nullptr;
  }

  /// Arena bytes init() needs, or 0 for an invalid spec.
  static std::size_t required_bytes(const CaseNoiseSpec& spec) noexcept {
    if (invalid_field(spec) != nullptr) return 0;
    const auto S = static_cast<std::size_t>(spec.slots);
    const int ports = spec.bank.keybed_ports + spec.bank.rail_ports + 1 + spec.bank.mic_count;
    return case_bank_bytes(spec.bank) + ModalBank<T>::required_bytes(spec.bank.modes, ports) +
           Arena::bytes_for<Slot>(S) +
           Arena::bytes_for<Event>(static_cast<std::size_t>(spec.event_capacity)) +
           Arena::bytes_for<double>(static_cast<std::size_t>(ModalBank<T>::kMaxPorts)) +
           7 * Arena::bytes_for<double>(S) + 2 * Arena::bytes_for<double>(S * S) +
           3 * Arena::bytes_for<int>(S);
  }

  /// Build in the arena (plan time). invalid_argument for an invalid spec (nothing touched);
  /// out_of_memory when the arena is too small (the instance is then not ready()).
  Status init(Arena& arena, const CaseNoiseSpec& spec) noexcept {
    if (invalid_field(spec) != nullptr) return Status::invalid_argument;
    ready_ = false;
    spec_ = spec;
    fs_ = spec.fs;
    T_ = 1.0 / spec.fs;
    if (const Status s = make_case_bank(spec.bank, arena, desc_); s != Status::ok) return s;
    if (const Status s = init_case_bank(bank_, arena, desc_, fs_); s != Status::ok) return s;
    sleep_energy_ = case_sleep_energy(desc_, fs_, spec.output_scale_fs_per_pa, spec.sleep_bound_dbfs);
    if (sleep_energy_ > 0.0)
      if (const Status s = bank_.set_sleep(sleep_energy_, spec.sleep_hold_s); s != Status::ok) return s;
    const auto S = static_cast<std::size_t>(spec.slots);
    slots_ = arena.alloc<Slot>(S);
    events_ = arena.alloc<Event>(static_cast<std::size_t>(spec.event_capacity));
    eff_ = arena.alloc<double>(static_cast<std::size_t>(ModalBank<T>::kMaxPorts));
    F_ = arena.alloc<double>(S);
    G_ = arena.alloc<double>(S);
    dphi_ = arena.alloc<double>(S);
    Ft_ = arena.alloc<double>(S);
    Gt_ = arena.alloc<double>(S);
    dphit_ = arena.alloc<double>(S);
    step_ = arena.alloc<double>(S);
    B_ = arena.alloc<double>(S * S);
    jac_ = arena.alloc<double>(S * S);
    part_ = arena.alloc<int>(S);
    idx_ = arena.alloc<int>(S);
    piv_ = arena.alloc<int>(S);
    if (slots_.empty() || events_.empty() || eff_.empty() || F_.empty() || G_.empty() || dphi_.empty() ||
        Ft_.empty() || Gt_.empty() || dphit_.empty() || step_.empty() || B_.empty() || jac_.empty() ||
        part_.empty() || idx_.empty() || piv_.empty())
      return Status::out_of_memory;
    n_slots_ = spec.slots;
    key_law_ = spec.key.felt.law();
    rail_law_ = spec.rail_felt.law();
    for (int p = 0; p < spec.pedal_count; ++p) pedal_law_[p] = spec.pedals[p].impactor.felt.law();
    for (int m = 0; m < desc_.mics; ++m) mic_port_[m] = case_mic_port(desc_, m);
    ready_ = true;
    reset();
    reset_counts();
    return Status::ok;
  }

  /// Forget the case: not ready(), no mic, no energy, nothing in the books or the counts, until init() builds
  /// one again. For an owner initialized again without a case: the last one's modes lie in an arena that may
  /// be gone, and no call here touches them but through bank() and description(), which are then the last
  /// one's. Plan time. Test: test_piano.cpp's "a piano initialized again has nothing of the last one".
  void drop() noexcept {
    ready_ = false;
    n_active_ = n_events_ = 0;
    slots_ = {};
    books_ = CaseBooks{};
    reset_counts();
  }

  // ---------------------------------------------------------------- events (audio thread)

  /// Key bottoming of a key (MIDI 21-108) at key speed key_speed_mps (in (0, kMaxSpeedMps]),
  /// before sample `offset` of the next process() block. False (nothing queued) for a key or
  /// speed out of range, before init(), or with the queue full (counted in dropped_events()).
  bool key_bottom(int midi_note, double key_speed_mps, int offset = 0) noexcept BDSM_NONBLOCKING {
    if (!note_ok(midi_note) || !speed_ok(key_speed_mps)) return false;
    return push(offset, CaseImpactKind::key_bottom, midi_note, key_speed_mps, spec_.key.mass_kg);
  }
  /// Hammer return of a key: a hammer of hammer_mass_kg landing at hammer_speed_mps (the speed
  /// StringKey's backcheck catches it at, as a magnitude) on the rail's felt.
  bool hammer_return(int midi_note, double hammer_mass_kg, double hammer_speed_mps,
                     int offset = 0) noexcept BDSM_NONBLOCKING {
    if (!note_ok(midi_note) || !speed_ok(hammer_speed_mps) ||
        !(hammer_mass_kg > 0.0 && hammer_mass_kg <= CaseNoiseSpec::kMaxMassKg))
      return false;
    return push(offset, CaseImpactKind::hammer_return, midi_note, hammer_speed_mps, hammer_mass_kg);
  }
  /// A pedal (0 <= pedal < pedal_count) landing on its down stop (press) or up stop (release)
  /// at speed_mps, taken from the controller's rate by the caller.
  bool pedal_impact(int pedal, bool press, double speed_mps, int offset = 0) noexcept BDSM_NONBLOCKING {
    if (!ready_ || pedal < 0 || pedal >= spec_.pedal_count || !speed_ok(speed_mps)) return false;
    return push(offset, press ? CaseImpactKind::pedal_press : CaseImpactKind::pedal_release, pedal, speed_mps,
                spec_.pedals[pedal].impactor.mass_kg);
  }

  // ---------------------------------------------------------------- processing

  /// Render n samples: mic m's pressure [Pa] into mics[m] for m < mics() (mics and its entries
  /// nullable). A CaseNoise that is not ready() has no mics and writes nothing. Audit keeps the
  /// energy books. n <= 0 writes nothing and leaves the queued events to the next block's start.
  template <bool Audit = false>
  void process(float* const* mics, int n, const CaseTelemetry* tel = nullptr) noexcept BDSM_NONBLOCKING {
    if (n <= 0) {  // no sample: every queued event is past the block
      if (ready_) carry_over(0);
      return;
    }
    if (!ready_) {
      silence(mics, tel, 0, n);
      return;
    }
    int next = 0;
    int k = 0;
    while (k < n) {
      const int at = next < n_events_ ? events_[static_cast<std::size_t>(next)].offset : n;
      if (n_active_ == 0 && bank_.asleep() && at > k) {  // nothing moves until the next event
        const int end = at < n ? at : n;
        silence(mics, tel, k, end);
        tick_ = (tick_ + (end - k)) % kControlPeriod;
        last_force_ = 0.0;
        k = end;
        continue;
      }
      StepBooks sb;
      [[maybe_unused]] double e0 = 0.0;  // read only by the audit
      if constexpr (Audit) e0 = energy();
      while (next < n_events_ && events_[static_cast<std::size_t>(next)].offset <= k)
        start(events_[static_cast<std::size_t>(next++)], sb);
      double p[kMaxMics] = {};
      step<Audit>(p, sb);
      if (mics != nullptr)
        for (int m = 0; m < desc_.mics; ++m)
          if (mics[m] != nullptr) mics[m][k] = static_cast<float>(p[m]);
      [[maybe_unused]] double rel = 0.0;
      if constexpr (Audit) rel = book(e0, sb);
      if (tel != nullptr) {
        if (tel->force != nullptr) tel->force[k] = static_cast<float>(last_force_);
        if (tel->energy != nullptr) tel->energy[k] = energy();
        if (tel->balance_error != nullptr) tel->balance_error[k] = rel;
      }
      ++k;
    }
    carry_over(next);
    time_ += n;
  }

  /// Silence: the case at rest, no impact in flight, no event queued, the clock and the books
  /// at zero; the counts go on (only init() begins them again). The bank stays awake (at rest) until its
  /// sleep hold has passed.
  void reset() noexcept BDSM_NONBLOCKING {
    if (!ready_) return;
    bank_.clear();
    for (Slot& s : slots_) s = Slot{};
    n_active_ = 0;
    n_events_ = 0;
    seq_ = 0;
    tick_ = 0;
    time_ = 0;
    last_force_ = 0.0;
    books_ = CaseBooks{};
    prev_gross_ = 0.0;
  }

  // ---------------------------------------------------------------- queries

  [[nodiscard]] bool ready() const noexcept { return ready_; }
  [[nodiscard]] const CaseNoiseSpec& spec() const noexcept { return spec_; }
  [[nodiscard]] const CaseDescription& description() const noexcept { return desc_; }
  [[nodiscard]] const ModalBank<T>& bank() const noexcept { return bank_; }
  [[nodiscard]] int mics() const noexcept { return ready_ ? desc_.mics : 0; }
  /// Stored energy: the case modes, plus each impact in flight's kinetic energy and felt potential; 0 before
  /// init() and after drop().
  [[nodiscard]] double energy() const noexcept BDSM_NONBLOCKING {
    if (!ready_) return 0.0;
    double e = bank_.energy();
    for (const Slot& s : slots_)
      if (s.active) e += fmadd(0.5 * s.mass, s.u * s.u, s.law.potential(s.d));
    return e;
  }
  [[nodiscard]] int active_impacts() const noexcept { return n_active_; }
  [[nodiscard]] int pending_events() const noexcept { return n_events_; }
  /// No impact in flight and the case bank asleep: process() then only writes zeros.
  [[nodiscard]] bool idle() const noexcept { return n_active_ == 0 && bank_.asleep(); }
  [[nodiscard]] double sleep_energy() const noexcept { return sleep_energy_; }
  [[nodiscard]] std::int64_t sample_time() const noexcept { return time_; }
  /// Sum of the contact forces of the last step [N].
  [[nodiscard]] double last_force() const noexcept { return last_force_; }
  [[nodiscard]] const CaseBooks& books() const noexcept { return books_; }
  [[nodiscard]] std::uint64_t solver_failures() const noexcept { return failures_; }
  [[nodiscard]] std::uint64_t newton_iterations() const noexcept { return iterations_; }
  [[nodiscard]] std::uint64_t law_evaluations() const noexcept { return evaluations_; }
  /// Steps that solved two or more contacts jointly.
  [[nodiscard]] std::uint64_t joint_solves() const noexcept { return joint_solves_; }
  [[nodiscard]] std::uint64_t steals() const noexcept { return steals_; }
  [[nodiscard]] std::uint64_t dropped_events() const noexcept { return dropped_; }

 private:
  /// Every count at zero (init(), drop()).
  void reset_counts() noexcept {
    failures_ = iterations_ = evaluations_ = joint_solves_ = steals_ = dropped_ = 0;
  }

  struct Slot {
    ContactLaw law;
    double mass = 0.0;
    double inv_mass = 0.0;
    double u = 0.0;  ///< velocity toward the case [m/s]
    double d = 0.0;  ///< felt compression [m] (negative: a gap)
    double force = 0.0;
    double f_prev = 0.0;
    double f_prev2 = 0.0;
    double ca = 0.0;  ///< the point: ca * port pa + cb * port pb (pb < 0: none)
    double cb = 0.0;
    double s_now = 0.0;  ///< step scratch: the point's flows and free increment
    double s_free = 0.0;
    double ddf = 0.0;
    std::uint64_t seq = 0;
    int pa = 0;
    int pb = -1;
    int source = 0;  ///< MIDI note or pedal
    CaseImpactKind kind = CaseImpactKind::key_bottom;
    bool active = false;
    bool joined = false;  ///< in this step's solve (part_)
  };

  struct Event {
    double speed = 0.0;
    double mass = 0.0;
    int offset = 0;
    int index = 0;
    CaseImpactKind kind = CaseImpactKind::key_bottom;
  };

  struct StepBooks {
    double injected = 0.0;
    double case_dissipated = 0.0;
    double contact_dissipated = 0.0;
    double caught = 0.0;
    double stolen = 0.0;
    double slept = 0.0;
    double gross = 0.0;
    double actual_min = 0.0;
  };

  struct JointResidual {
    double merit = 0.0;
    int live = 0;
    int last_live = -1;
    bool ok = true;
  };

  static bool impactor_ok(const ImpactorSpec& s) noexcept {
    return s.mass_kg > 0.0 && s.mass_kg <= CaseNoiseSpec::kMaxMassKg && s.felt.law().valid();
  }
  [[nodiscard]] bool note_ok(int note) const noexcept BDSM_NONBLOCKING {
    return ready_ && note >= kBoardLowestNote && note <= kBoardHighestNote;
  }
  static bool speed_ok(double v) noexcept BDSM_NONBLOCKING {
    return v > 0.0 && v <= CaseNoiseSpec::kMaxSpeedMps;
  }

  bool push(int offset, CaseImpactKind kind, int index, double speed, double mass) noexcept BDSM_NONBLOCKING {
    if (n_events_ >= spec_.event_capacity) {
      ++dropped_;
      return false;
    }
    Event e;
    e.offset = offset < 0 ? 0 : offset;
    e.kind = kind;
    e.index = index;
    e.speed = speed;
    e.mass = mass;
    int i = n_events_;  // stable: after every queued event at the same or an earlier offset
    while (i > 0 && events_[static_cast<std::size_t>(i - 1)].offset > e.offset) {
      events_[static_cast<std::size_t>(i)] = events_[static_cast<std::size_t>(i - 1)];
      --i;
    }
    events_[static_cast<std::size_t>(i)] = e;
    ++n_events_;
    return true;
  }

  /// The end of a block: the queued events from `next` on are past it, so they take effect at
  /// the start of the next block, before its own; they move to the queue's front, in order, at
  /// offset 0 (push() files a new event at offset 0 after them).
  void carry_over(int next) noexcept BDSM_NONBLOCKING {
    const int left = n_events_ - next;
    for (int i = 0; i < left; ++i) {
      events_[static_cast<std::size_t>(i)] = events_[static_cast<std::size_t>(next + i)];
      events_[static_cast<std::size_t>(i)].offset = 0;
    }
    n_events_ = left;
  }

  void silence(float* const* mics, const CaseTelemetry* tel, int from,
               int to) const noexcept BDSM_NONBLOCKING {
    if (mics != nullptr)
      for (int m = 0; m < desc_.mics; ++m)
        if (mics[m] != nullptr)
          for (int k = from; k < to; ++k) mics[m][k] = 0.0f;
    if (tel != nullptr)
      for (int k = from; k < to; ++k) {
        if (tel->force != nullptr) tel->force[k] = 0.0f;
        if (tel->energy != nullptr) tel->energy[k] = 0.0;
        if (tel->balance_error != nullptr) tel->balance_error[k] = 0.0;
      }
  }

  /// The point between ports first .. first + count - 1 at keyboard coordinate y in [0, 1].
  static void place(Slot& s, int first, int count, double y, double sign) noexcept BDSM_NONBLOCKING {
    if (count == 1) {
      s.pa = first;
      s.ca = sign;
      s.pb = -1;
      s.cb = 0.0;
      return;
    }
    const double x = y * static_cast<double>(count - 1);
    int p = static_cast<int>(x);
    if (p > count - 2) p = count - 2;
    if (p < 0) p = 0;
    const double t = x - static_cast<double>(p);
    s.pa = first + p;
    s.ca = sign * (1.0 - t);
    s.pb = first + p + 1;
    s.cb = sign * t;
  }

  void start(const Event& ev, StepBooks& sb) noexcept BDSM_NONBLOCKING {
    int s = -1;
    for (int i = 0; i < n_slots_ && s < 0; ++i)
      if (!slots_[static_cast<std::size_t>(i)].active) s = i;
    if (s < 0) {  // every slot in flight: the oldest impact gives way
      s = 0;
      for (int i = 1; i < n_slots_; ++i)
        if (slots_[static_cast<std::size_t>(i)].seq < slots_[static_cast<std::size_t>(s)].seq) s = i;
      const Slot& old = slots_[static_cast<std::size_t>(s)];
      sb.stolen += fmadd(0.5 * old.mass, old.u * old.u, old.law.potential(old.d));
      ++steals_;
      --n_active_;
    }
    Slot& sl = slots_[static_cast<std::size_t>(s)];
    sl = Slot{};
    const double y = static_cast<double>(ev.index - kBoardLowestNote) /
                     static_cast<double>(kBoardHighestNote - kBoardLowestNote);
    switch (ev.kind) {
      case CaseImpactKind::key_bottom:
        place(sl, CaseDescription::keybed_port(0), desc_.keybed_ports, y, 1.0);
        sl.law = key_law_;
        break;
      case CaseImpactKind::hammer_return:
        place(sl, desc_.rail_port(0), desc_.rail_ports, y, 1.0);
        sl.law = rail_law_;
        break;
      case CaseImpactKind::pedal_press:
      case CaseImpactKind::pedal_release: {
        const double w = spec_.pedals[ev.index].lyre_weight;
        place(sl, desc_.lyre_port(), 1, 0.0, ev.kind == CaseImpactKind::pedal_press ? w : -w);
        sl.law = pedal_law_[ev.index];
        break;
      }
    }
    sl.kind = ev.kind;
    sl.source = ev.index;
    sl.mass = ev.mass;
    sl.inv_mass = 1.0 / ev.mass;
    sl.u = ev.speed;
    sl.d = -2.0 * ev.speed * T_;  // two samples of travel: the first contact step starts at F = 0
    sl.seq = ++seq_;
    sl.active = true;
    ++n_active_;
    sb.injected = fmadd(0.5 * ev.mass, ev.speed * ev.speed, sb.injected);
  }

  [[nodiscard]] static double point(std::span<const double> row, const Slot& s) noexcept BDSM_NONBLOCKING {
    double v = s.ca * row[static_cast<std::size_t>(s.pa)];
    if (s.pb >= 0) v = fmadd(s.cb, row[static_cast<std::size_t>(s.pb)], v);
    return v;
  }

  /// B_ij = delta_ij T / m_i + c_i^T Y0 c_j.
  [[nodiscard]] double coupling(const Slot& a, const Slot& b, bool same) const noexcept BDSM_NONBLOCKING {
    double v = same ? T_ * a.inv_mass : 0.0;
    v = fmadd(a.ca * b.ca, bank_.Y0(a.pa, b.pa), v);
    if (b.pb >= 0) v = fmadd(a.ca * b.cb, bank_.Y0(a.pa, b.pb), v);
    if (a.pb >= 0) {
      v = fmadd(a.cb * b.ca, bank_.Y0(a.pb, b.pa), v);
      if (b.pb >= 0) v = fmadd(a.cb * b.cb, bank_.Y0(a.pb, b.pb), v);
    }
    return v;
  }

  [[nodiscard]] Slot& part(int i) noexcept BDSM_NONBLOCKING {
    return slots_[static_cast<std::size_t>(part_[static_cast<std::size_t>(i)])];
  }
  [[nodiscard]] double& Bm(int i, int j, int A) noexcept BDSM_NONBLOCKING {
    return B_[static_cast<std::size_t>(i) * static_cast<std::size_t>(A) + static_cast<std::size_t>(j)];
  }

  template <bool Audit>
  void step(double* p, StepBooks& sb) noexcept BDSM_NONBLOCKING {
    const double dt = T_;
    const double h = 0.5 * dt;
    bank_.free_pass(nullptr);
    bool any = false;
    double total = 0.0;
    if (n_active_ > 0) {  // the ringing case alone skips the impact bookkeeping
      const std::span<const double> fnow = bank_.flow_now_row();
      const std::span<const double> ffree = bank_.flow_free_row();
      int A = 0;
      for (int i = 0; i < n_slots_; ++i) {
        Slot& c = slots_[static_cast<std::size_t>(i)];
        c.force = 0.0;
        c.joined = false;
        if (!c.active) continue;
        c.s_now = point(fnow, c);
        c.s_free = point(ffree, c);
        c.ddf = fmadd(dt, c.u, -h * (c.s_now + c.s_free));
        if (c.d > 0.0 || c.d + c.ddf > 0.0) {
          c.joined = true;
          part_[static_cast<std::size_t>(A++)] = i;
        }
      }
      if (A > 0) solve(A);
      const int P = bank_.ports();
      for (int q = 0; q < P; ++q) eff_[static_cast<std::size_t>(q)] = 0.0;
      for (const Slot& c : slots_) {
        if (!c.active || c.force == 0.0) continue;
        eff_[static_cast<std::size_t>(c.pa)] = fmadd(c.ca, c.force, eff_[static_cast<std::size_t>(c.pa)]);
        if (c.pb >= 0)
          eff_[static_cast<std::size_t>(c.pb)] = fmadd(c.cb, c.force, eff_[static_cast<std::size_t>(c.pb)]);
        total += c.force;
        any = true;
      }
    }
    last_force_ = total;
    bank_.template apply<Audit>(any ? eff_.data() : nullptr);
    if constexpr (Audit) {
      sb.case_dissipated += bank_.last_audit().dissipated;
      sb.gross += bank_.last_audit().gross_work;
    }
    const std::span<const double> fend = bank_.flow_end_row();
    for (Slot& c : slots_) {
      if (n_active_ == 0) break;
      if (!c.active) continue;
      const double F = c.force;
      const double u1 = fmadd(-dt * c.inv_mass, F, c.u);
      const double s_end = point(fend, c);
      const double d1 = c.d + h * ((c.u + u1) - (c.s_now + s_end));
      if constexpr (Audit) {
        if (c.d > 0.0 || d1 > 0.0) {
          sb.contact_dissipated += c.law.step_dissipation(c.d, d1, dt);
          const double actual = F * (d1 - c.d) - (c.law.potential(d1) - c.law.potential(c.d));
          sb.actual_min = std::fmin(sb.actual_min, actual);
          sb.gross += std::fabs(F) * h * (std::fabs(c.u + u1) + std::fabs(c.s_now + s_end));
        }
      }
      c.u = u1;
      c.d = d1;
      c.f_prev2 = c.f_prev;
      c.f_prev = F;
      if (!(d1 > 0.0) && !(u1 > 0.0)) {  // open and not approaching: caught
        sb.caught = fmadd(0.5 * c.mass, u1 * u1, sb.caught);
        c.active = false;
        --n_active_;
      }
    }
    if (++tick_ >= kControlPeriod) {
      tick_ = 0;
      const double slept = bank_.control_tick();
      if constexpr (Audit) sb.slept += slept;
    }
    for (int m = 0; m < desc_.mics; ++m) {
      const int q = mic_port_[m];
      p[m] = (bank_.flow_end(q) - bank_.flow_now(q)) * fs_;
    }
  }

  /// Books one step and returns its relative balance error.
  double book(double e0, const StepBooks& sb) noexcept BDSM_NONBLOCKING {
    const double e1 = energy();
    const double out = sb.case_dissipated + sb.contact_dissipated + sb.caught + sb.stolen + sb.slept;
    const double err = (e1 - e0) - (sb.injected - out);
    const double denom = std::fmax(std::fmax(std::fmax(e0, e1), sb.injected + std::fabs(out)),
                                   std::fmax(std::fmax(sb.gross, prev_gross_), 1e-30));
    prev_gross_ = sb.gross;
    const double rel = std::fabs(err) / denom;
    books_.injected += sb.injected;
    books_.case_dissipated += sb.case_dissipated;
    books_.contact_dissipated += sb.contact_dissipated;
    books_.caught += sb.caught;
    books_.stolen += sb.stolen;
    books_.slept += sb.slept;
    books_.contact_actual_min = std::fmin(books_.contact_actual_min, sb.actual_min);
    books_.max_balance_error = std::fmax(books_.max_balance_error, rel);
    return rel;
  }

  // ---- the contact solve

  void count(const ContactSolve& s, int iterations) noexcept BDSM_NONBLOCKING {
    iterations_ += static_cast<std::uint64_t>(iterations);
    evaluations_ += static_cast<std::uint64_t>(s.evaluations);
  }

  /// The scalar solve with the other forces held (ddf includes them), retried when it misses:
  /// it continues from its bracket for kRetryIterations more, then starts afresh from the
  /// passive end (Cluster::contact_update_retried).
  ContactSolve scalar(const Slot& c, double ddf, double half_T_b, double warm) noexcept BDSM_NONBLOCKING {
    if (c.d <= 0.0 && c.d + ddf <= 0.0) return ContactSolve{};  // open and cannot close: F = 0
    ContactResume where;
    const ContactSolve s =
        solve_contact(c.law, c.d, ddf, half_T_b, T_, warm, kScalarIterations, kRelTol, &where);
    count(s, s.iterations);
    if (s.converged) return s;
    const ContactSolve r =
        solve_contact_resume(c.law, c.d, ddf, half_T_b, T_, where, kRetryIterations, kRelTol);
    count(r, r.iterations - where.iterations);
    if (r.converged) return r;
    const ContactSolve f = solve_contact(c.law, c.d, ddf, half_T_b, T_, r.force, kScalarIterations, kRelTol);
    count(f, f.iterations);
    return f;
  }

  /// Gauss-Seidel update of participant i in the joint problem (the others held).
  bool update(int i, int A) noexcept BDSM_NONBLOCKING {
    const double h = 0.5 * T_;
    double ddf = part(i).ddf;
    for (int j = 0; j < A; ++j)
      if (j != i) ddf = fmadd(-h * Bm(i, j, A), F_[static_cast<std::size_t>(j)], ddf);
    const ContactSolve s = scalar(part(i), ddf, h * Bm(i, i, A), F_[static_cast<std::size_t>(i)]);
    F_[static_cast<std::size_t>(i)] = s.force;
    return s.converged;
  }

  /// G_c = F_c - Phi_c(x_c(F)) and Phi_c' for the participants, with the cluster's tolerance
  /// (Cluster::joint_residual): rel_tol F_c plus the rounding of x_c times Phi_c'. A contact
  /// clamped by its damping by its own force whose residual misses gets the law's linear
  /// extension past the clamp boundary for the Newton step, as there.
  JointResidual residual(int A, std::span<const double> F, std::span<double> G,
                         std::span<double> dphi) noexcept BDSM_NONBLOCKING {
    const double h = 0.5 * T_;
    JointResidual jr;
    for (int c = 0; c < A; ++c) {
      const auto cu = static_cast<std::size_t>(c);
      const Slot& s = part(c);
      double x = s.d + s.ddf;
      double x_scale = std::fabs(s.d) + std::fabs(s.ddf);
      for (int j = 0; j < A; ++j) {
        const double dx = h * Bm(c, j, A) * F[static_cast<std::size_t>(j)];
        x -= dx;
        x_scale += std::fabs(dx);
      }
      ContactLaw::Eval ev;
      if (s.d > 0.0 || x > 0.0) {
        ev = s.law.eval(s.d, x, T_);
        ++evaluations_;
      }
      const double g = F[cu] - ev.phi;
      G[cu] = g;
      dphi[cu] = ev.dphi;
      if (F[cu] > 0.0 || ev.phi > 0.0) {
        ++jr.live;
        jr.last_live = c;
      }
      jr.merit = fmadd(g, g, jr.merit);
      const double tol = fmadd(kRelTol, std::fmax(std::fabs(F[cu]), kContactTinyForce),
                               8.0 * kContactEps * ev.dphi * x_scale);
      if (!(std::fabs(g) <= tol)) {
        jr.ok = false;
        const double lam = s.law.c / s.law.k;
        if (ev.phi == 0.0 && ev.fe > 0.0 && s.law.c > 0.0 &&
            1.0 + lam * (fmadd(h * Bm(c, c, A), F[cu], x) - s.d) / T_ > 0.0) {
          G[cu] = fmadd(-ev.fe, 1.0 + lam * (x - s.d) / T_, F[cu]);
          dphi[cu] = ev.fe * lam / T_;
        }
      }
    }
    return jr;
  }

  /// One Newton step on the live contacts with backtracking on sum G^2: true if it lowered the
  /// merit (F_, G_ and dphi_ then hold the new point and its residual).
  bool newton(int A, double merit) noexcept BDSM_NONBLOCKING {
    const double h = 0.5 * T_;
    int m = 0;
    for (int c = 0; c < A; ++c)
      if (F_[static_cast<std::size_t>(c)] > 0.0 || G_[static_cast<std::size_t>(c)] < 0.0)
        idx_[static_cast<std::size_t>(m++)] = c;
    if (m == 0) return false;
    const auto mu = static_cast<std::size_t>(m);
    for (std::size_t i = 0; i < mu; ++i) {
      const int ci = idx_[i];
      const double s = h * dphi_[static_cast<std::size_t>(ci)];
      for (std::size_t j = 0; j < mu; ++j)
        jac_[i * mu + j] = fmadd(s, Bm(ci, idx_[j], A), i == j ? 1.0 : 0.0);
      step_[i] = -G_[static_cast<std::size_t>(ci)];
    }
    if (!la::lu_factor(jac_.data(), m, piv_.data())) return false;
    la::lu_solve(jac_.data(), piv_.data(), m, step_.data());
    for (std::size_t i = 0; i < mu; ++i)
      if (!std::isfinite(step_[i])) return false;
    double t = 1.0;
    for (int b = 0; b < kBacktracks; ++b, t *= 0.25) {
      for (int c = 0; c < A; ++c) Ft_[static_cast<std::size_t>(c)] = F_[static_cast<std::size_t>(c)];
      for (std::size_t i = 0; i < mu; ++i) {
        const auto ci = static_cast<std::size_t>(idx_[i]);
        Ft_[ci] = std::fmax(0.0, fmadd(t, step_[i], F_[ci]));
      }
      ++iterations_;
      const JointResidual jr = residual(A, Ft_, Gt_, dphit_);
      if (jr.merit < merit) {
        for (int c = 0; c < A; ++c) {
          const auto cu = static_cast<std::size_t>(c);
          F_[cu] = Ft_[cu];
          G_[cu] = Gt_[cu];
          dphi_[cu] = dphit_[cu];
        }
        return true;
      }
    }
    return false;
  }

  /// Several participants: true when the joint residual meets its tolerance (or one live
  /// contact's scalar solve converged with the others dead).
  bool solve_joint(int A) noexcept BDSM_NONBLOCKING {
    ++joint_solves_;
    for (int i = 0; i < A; ++i)
      for (int j = 0; j < A; ++j) Bm(i, j, A) = coupling(part(i), part(j), i == j);
    JointResidual jr = residual(A, F_, G_, dphi_);
    if (jr.ok) return true;
    for (int i = 0; i < A; ++i) {  // poor warm starts (onset, release, a clamp): scalar updates
      const auto iu = static_cast<std::size_t>(i);
      const double scale = std::fmax(std::fabs(F_[iu]), std::fabs(F_[iu] - G_[iu]));
      if (std::fabs(G_[iu]) > kWarmTol * scale || scale == 0.0) update(i, A);
    }
    for (int it = 0; it < kJointIterations; ++it) {
      jr = residual(A, F_, G_, dphi_);
      if (jr.ok) return true;
      if (jr.live <= 1) {  // the others are open with no force: one scalar problem
        if (jr.last_live < 0) return true;
        const bool ok = update(jr.last_live, A);
        const JointResidual again = residual(A, F_, G_, dphi_);
        if (again.ok || (again.live <= 1 && ok)) return true;
        continue;
      }
      if (!newton(A, jr.merit))
        for (int i = 0; i < A; ++i) update(i, A);
    }
    for (int s = 0; s < kSweeps; ++s) {
      for (int i = 0; i < A; ++i) update(i, A);
      if (residual(A, F_, G_, dphi_).ok) return true;
    }
    return false;
  }

  /// Forces of the participants part_[0, A); an impact in flight whose free motion cannot close
  /// joins when the others' forces would close it, and the solve repeats.
  void solve(int A) noexcept BDSM_NONBLOCKING {
    for (int i = 0; i < A; ++i) {
      const Slot& c = part(i);
      const double extrap = (c.f_prev > 0.0 && c.f_prev2 > 0.0) ? fmadd(2.0, c.f_prev, -c.f_prev2) : 0.0;
      F_[static_cast<std::size_t>(i)] = std::fmax(extrap, 0.0);
    }
    for (;;) {
      bool ok = true;
      if (A == 1) {
        Slot& c = part(0);
        const ContactSolve s = scalar(c, c.ddf, 0.5 * T_ * coupling(c, c, true), F_[0]);
        F_[0] = s.force;
        ok = s.converged;
      } else {
        ok = solve_joint(A);
      }
      for (int i = 0; i < A; ++i) part(i).force = F_[static_cast<std::size_t>(i)];
      const int before = A;
      if (n_active_ > A) {
        for (int s = 0; s < n_slots_; ++s) {
          Slot& c = slots_[static_cast<std::size_t>(s)];
          if (!c.active || c.joined) continue;
          double x = c.d + c.ddf;
          for (int j = 0; j < before; ++j)
            x = fmadd(-0.5 * T_ * coupling(c, part(j), false), part(j).force, x);
          if (x > 0.0) {
            c.joined = true;
            F_[static_cast<std::size_t>(A)] = 0.0;
            part_[static_cast<std::size_t>(A++)] = s;
          }
        }
      }
      if (A == before) {
        if (!ok) ++failures_;
        return;
      }
    }
  }

  CaseNoiseSpec spec_;
  CaseDescription desc_;
  ModalBank<T> bank_;
  std::span<Slot> slots_;
  std::span<Event> events_;
  std::span<double> eff_;
  std::span<double> F_, G_, dphi_, Ft_, Gt_, dphit_, step_, B_, jac_;
  std::span<int> part_, idx_, piv_;
  ContactLaw key_law_;
  ContactLaw rail_law_;
  ContactLaw pedal_law_[CaseNoiseSpec::kMaxPedals];
  int mic_port_[kMaxMics] = {};
  CaseBooks books_;
  double fs_ = 48000.0;
  double T_ = 1.0 / 48000.0;
  double sleep_energy_ = 0.0;
  double last_force_ = 0.0;
  double prev_gross_ = 0.0;
  std::int64_t time_ = 0;
  std::uint64_t seq_ = 0;
  std::uint64_t failures_ = 0;
  std::uint64_t iterations_ = 0;
  std::uint64_t evaluations_ = 0;
  std::uint64_t joint_solves_ = 0;
  std::uint64_t steals_ = 0;
  std::uint64_t dropped_ = 0;
  int n_slots_ = 0;
  int n_active_ = 0;
  int n_events_ = 0;
  int tick_ = 0;
  bool ready_ = false;
};

}  // namespace bdsm
