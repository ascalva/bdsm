#pragma once
// -- Assemblies / StringKey: one piano key, its strings on a lumped board, struck by a felt hammer ----------
// OBJECT:    one piano key: 1-3 unison stiff strings, each two Craig-Bampton polarizations, on one
//            port of a lumped board, struck by a rigid hammer through Hunt-Crossley felt contacts, with
//            an optional damper on every string and optional sub-stepping of the hammer side; all in
//            one cluster, rendered as the board's velocity; serially, or as its cluster's jobs on a
//            bound executor.
// INVARIANT: process() through jobs gives the bits of the serial process() (outputs, telemetry,
//            states, the catch, the balance, the observed doubles) at every participant count; the
//            observer changes nothing (assembly_process.hpp); with Audit the per-sample balance E+ - E
//            = ext_work - dissipated - caught + parametric_work holds to the cluster's T3 bound
//            (max_balance_error); init() refuses an invalid spec before touching the arena.
// ENFORCED:  structural (the serial loop and the job's hooks call one set of per-sample functions:
//            sample_energy, catch_hammers, end_sample); test: test_assembly_process.cpp's "StringKey: the
//            observer sees each output in double, the bits process() casts, and changes nothing", "the
//            assemblies through jobs give the serial process()'s bits, serial executors" and its
//            threaded twin; test_string_key.cpp ("init rejects out-of-range spec fields before touching
//            the arena" and the strike's and tuning's cases); test_substep_dampers.cpp (the damper and
//            the balance).
// SEE:       DESIGN.md "Piano assembly"; ADR-0001 3-5; ADR-0002 6 (sub-stepping), Q3 (dampers);
//            assembly_process.hpp (the observer and the job path); cluster.hpp and cluster_job.hpp
//            (the cluster and its job); dampers.hpp (the damper driver).
//
// StringKey: one piano key for M2. 1-3 unison stiff strings, each with a vertical and
// a horizontal polarization (Craig-Bampton), on one bridge segment of a lumped board,
// struck by a hammer (rigid-body mass with Hunt-Crossley felt). DESIGN.md "Piano
// assembly"; ADR-0001 sections 3-5.
//
// The output is the board velocity at the segment times output_gain. Telemetry taps
// record the contact, hammer, board and a string pickup per sample.

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>

#include "bdsm/assemblies/assembly_process.hpp"
#include "bdsm/assemblies/bridge.hpp"
#include "bdsm/assemblies/dampers.hpp"
#include "bdsm/config.hpp"
#include "bdsm/fp.hpp"
#include "bdsm/junctions/cluster.hpp"
#include "bdsm/junctions/contact.hpp"
#include "bdsm/junctions/multi_cluster_job.hpp"
#include "bdsm/resonators/cb_string.hpp"
#include "bdsm/resonators/modal_bank.hpp"
#include "bdsm/resonators/string_modes.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/rt/job.hpp"

namespace bdsm {

struct HammerSpec {
  /// Fastest hammer [m/s] a key takes: StringKey::invalid_field refuses a v_min_mps or
  /// v_max_mps above it and strike() a faster throw. Real hammers stay below about 7 m/s;
  /// a 1e50 m/s throw rendered non-finite output that a normal restrike did not clear.
  static constexpr double kMaxSpeedMps = 100.0;

  double mass_kg = 8.0e-3;
  double felt_force_1mm_n = 130.0;  ///< felt force on each string at 1 mm compression (sets k with alpha)
  double felt_alpha = 2.6;          ///< Hunt-Crossley exponent
  double felt_lambda_s_m = 0.1;     ///< Hunt-Crossley damping c / k [s/m]
  double strike_position = 0.125;   ///< fraction of L
  /// Signed, in [-1, 1]: the hammer's tilt from the board normal is hammer_tilt_rad(h) =
  /// sign(h) atan2(|h|, 1 - |h|), odd in h (ADR-0002 4.3, amending ADR-0001 9.4); the default
  /// +0.05 is M2's direction tan(theta) = 0.05/0.95 (99.86% vertical, 5.26% horizontal).
  double horizontal_fraction = 0.05;
  double v_min_mps = 0.5;          ///< hammer speed at MIDI velocity 0
  double v_max_mps = 6.0;          ///< hammer speed at MIDI velocity 127
  double catch_distance_m = 0.01;  ///< backcheck: a hammer this far below the string is caught
  /// Contact width along the string [m] (ADR-0001 9.17, ADR-0002 B7): the hammer port's weights
  /// are the mode shapes averaged over it (set_span_port), which multiplies mode n by
  /// sinc(n pi b / 2L); 0 is a point contact. The span must lie inside every unison string.
  double width_m = 0.0;

  [[nodiscard]] ContactLaw felt_law() const noexcept {
    return ContactLaw::from_reference(felt_force_1mm_n, 1e-3, felt_alpha, felt_lambda_s_m);
  }
  /// v = v_min (v_max / v_min)^(vel / 127), DESIGN.md "Dynamics": exactly v_min at velocity
  /// 0, exactly v_max at 127, and between them clamped into [min, max] of the two. Rounding
  /// put the formula's v(127) above v_max (100.00000000000001 for v_min 0.3, v_max 100), and
  /// strike() refused the loudest note of a valid spec. Outside [0, 127] the curve
  /// extrapolates. Real-time safe and called from strike_velocity on the audio thread, but
  /// not marked BDSM_NONBLOCKING: the attribute is part of a clang function type, and pybind11
  /// cannot bind such a member pointer.
  [[nodiscard]] double speed_for_velocity(double midi_velocity) const noexcept {
    if (midi_velocity == 0.0) return v_min_mps;
    if (midi_velocity == 127.0) return v_max_mps;
    const double v = v_min_mps * std::pow(v_max_mps / v_min_mps, midi_velocity / 127.0);
    if (!(midi_velocity > 0.0 && midi_velocity < 127.0)) return v;  // extrapolated, or NaN
    const double lo = std::fmin(v_min_mps, v_max_mps);
    const double hi = std::fmax(v_min_mps, v_max_mps);
    return v < lo ? lo : (v > hi ? hi : v);  // a NaN v (from a NaN spec) stays NaN
  }
};

/// Lumped board at one bridge segment: one mode from mass, resistance and stiffness
/// (overdamped with the defaults: a resistive board, ADR-0001 9.7).
struct LumpedBoardSpec {
  /// Lightest board [kg] a key takes (StringKey::invalid_field); a 1e-30 kg board renders NaN.
  static constexpr double kMinMassKg = 1.0e-6;

  double mass_kg = 0.02;
  double resistance_kg_s = 500.0;
  double stiffness_n_m = 2.0e5;
};

struct StringKeySpec {
  static constexpr int kMaxUnison = 3;
  /// Magnitude limits StringKey::invalid_field enforces beyond finiteness and sign (with
  /// HammerSpec::kMaxSpeedMps and LumpedBoardSpec::kMinMassKg); the defaults sit far inside.
  /// Past them a finite spec rendered NaN (a 1e300 output gain, a 1e100 admittance factor)
  /// or, at fs near 1e12 Hz, overflowed the int hold-tick count of ModalBank::init.
  static constexpr double kMaxFsHz = 1.0e7;
  static constexpr double kMaxHorizontalAdmittanceFactor = 10.0;
  static constexpr double kMaxOutputGain = 1.0e6;  ///< bound on |output_gain|

  int midi_note = 60;
  int unison = 1;
  StringPhysics strings[kMaxUnison];
  /// Offset of each unison string's first partial [cents], applied through its tension.
  double detune_cents[kMaxUnison] = {0.0, 0.0, 0.0};
  HammerSpec hammer;
  LumpedBoardSpec board;
  double horizontal_admittance_factor = 0.1;  ///< horizontal polarization sees this x Y_segment
  /// First-partial offset of the horizontal polarization [cents]. With none, the combination of
  /// polarizations that does not move the bridge is an exact dark mode and the aftersound
  /// never reaches the board (Weinreich's mechanism needs a small mistuning).
  double polarization_detune_cents = 0.0;
  double pickup_position = 0.37;  ///< string pickup tap (fraction of L)
  double output_gain = 1.0;       ///< board velocity [m/s] -> output
  bool attach_to_board = true;    ///< false: bridge end fixed (uncoupled string)
  double fs = 48000.0;
  /// Sub-steps of the hammer contact per host step (ADR-0002 section 6): 0 keeps the key at the
  /// host rate (ADR-0001's step); K >= 1 advances the hammer, the strings' modes (designed at
  /// K fs, the host rate's mode set) and the contacts in K sub-steps, with each string's boundary
  /// at the host rate (Cluster::add_substep_group). K = 1 is ADR-0001's step in the sub-stepped
  /// variables (a test of the scheme); the selection table gives K per key (substep_count).
  /// At most SubstepGroup::kMaxSubsteps, and only with attach_to_board.
  int substeps = 0;
  /// The strings carry the added partial (ADR-0016; cb_string.hpp), so that hammers and dampers touch them
  /// without the bridge. false builds them without it, and every touch is then solved together with the
  /// bridge, as a touch close to the bridge always is: for the tests of that step, and to compare the two.
  bool added_partial = true;
  /// A damper on the key's strings (ADR-0002 Q3; dampers.hpp). With damper.has_damper every
  /// string gets a third interior port and a fourth, the felt's two points (with damper.two_points false the
  /// third alone; configure_damper with the spec's position, width
  /// and T60: span weights, the warping compensation at the strings' step, the dashpot at c_full =
  /// damper_c_for_t60), and the key's DamperDriver (one damper on every string, engaged at init)
  /// commits its c through the host update service, sub-stepped or not (StringKey::damper()).
  /// Off by default (the M2 key); default_piano_damper(note) gives the table's.
  DamperKeySpec damper{.has_damper = false};
  /// The participant bound of the key's cluster (Cluster::Capacity::max_participants): the most
  /// participants a job of it may run with once an executor is bound to it (Cluster::bind_executor;
  /// the job path, cluster_job.hpp), 0 .. rt::JobPlan::kMaxParticipants (64); 0: no job path, and
  /// nothing carved for it. Fixed at init(), whose prepare() builds the cluster's job plan for this
  /// bound. A sub-stepped key's fast cluster keeps Capacity's default: its host steps it, and while
  /// held it refuses an executor. BridgeKey takes its cluster's from its key spec too; KeyChord takes
  /// its own (KeyChordSpec::max_participants).
  int max_participants = 1;
};

/// Per-sample telemetry buffers (each nullable, length n).
struct KeyTelemetry {
  float* force = nullptr;            ///< total hammer force on the strings [N] (sub-stepped: the step mean)
  float* compression = nullptr;      ///< largest felt compression [m]
  float* hammer_velocity = nullptr;  ///< [m/s]
  float* iterations = nullptr;       ///< Newton iterations this sample (all contacts)
  float* board_velocity = nullptr;   ///< segment velocity [m/s]
  float* bridge_force = nullptr;     ///< force of the strings on the segment [N]
  float* pickup = nullptr;           ///< vertical velocity of string 0 at the pickup [m/s]
  double* energy = nullptr;          ///< stored energy after the step [J] (costs O(modes))
  double* balance_error = nullptr;   ///< per-step audit error, normalized (audit renders)
};

template <class T>
class StringKey {
 public:
  static constexpr int kMaxUnison = StringKeySpec::kMaxUnison;
  static constexpr int kInterior = 2;    // hammer port, pickup port
  static constexpr int kDamperPort = 2;  // the felt's (first) port, with spec.damper.has_damper

  /// The first field of spec that init() rejects, as a short name ("unison", "fs",
  /// "hammer.felt", "strings", ...), or nullptr when spec is valid. Off the audio thread.
  /// Besides finiteness and sign it bounds the magnitudes that rendered NaN when finite but
  /// absurd: fs <= StringKeySpec::kMaxFsHz, both hammer speeds <= HammerSpec::kMaxSpeedMps,
  /// board mass >= LumpedBoardSpec::kMinMassKg, horizontal_admittance_factor <=
  /// StringKeySpec::kMaxHorizontalAdmittanceFactor, |output_gain| <= StringKeySpec::kMaxOutputGain,
  /// and max_participants within 0 .. rt::JobPlan::kMaxParticipants (the job path's sanity limit).
  /// strings and detune_cents are read only below a unison already checked to be in
  /// [1, kMaxUnison]. "strings" covers physics out of range (string_physics_valid) and a
  /// polarization whose fundamental is not below min(max_freq_hz, 0.45 fs).
  static const char* invalid_field(const StringKeySpec& spec) noexcept {
    if (spec.unison < 1 || spec.unison > kMaxUnison) return "unison";
    if (!positive_at_most(spec.fs, StringKeySpec::kMaxFsHz)) return "fs";
    const HammerSpec& hs = spec.hammer;
    if (!finite_positive(hs.mass_kg)) return "hammer.mass_kg";
    // felt_force_1mm_n, felt_alpha and felt_lambda_s_m, through the law they make.
    const ContactLaw law = hs.felt_law();
    if (!law.valid() || !std::isfinite(law.k) || !std::isfinite(law.c) || !std::isfinite(law.alpha))
      return "hammer.felt";
    if (!inside_unit(hs.strike_position)) return "hammer.strike_position";
    if (!(hs.horizontal_fraction >= -1.0 && hs.horizontal_fraction <= 1.0))
      return "hammer.horizontal_fraction";
    if (!positive_at_most(hs.v_min_mps, HammerSpec::kMaxSpeedMps)) return "hammer.v_min_mps";
    if (!positive_at_most(hs.v_max_mps, HammerSpec::kMaxSpeedMps)) return "hammer.v_max_mps";
    if (!finite_positive(hs.catch_distance_m)) return "hammer.catch_distance_m";
    const LumpedBoardSpec& bs = spec.board;
    ModeCoeffs bc;
    if (!(bs.mass_kg >= LumpedBoardSpec::kMinMassKg) || !std::isfinite(bs.mass_kg) ||
        !std::isfinite(bs.resistance_kg_s) || !std::isfinite(bs.stiffness_n_m) ||
        design_physical_mode(bs.mass_kg, bs.resistance_kg_s, bs.stiffness_n_m, spec.fs, bc) != Status::ok)
      return "board";
    if (!(spec.horizontal_admittance_factor >= 0.0 &&
          spec.horizontal_admittance_factor <= StringKeySpec::kMaxHorizontalAdmittanceFactor))
      return "horizontal_admittance_factor";
    if (!std::isfinite(spec.polarization_detune_cents)) return "polarization_detune_cents";
    if (!inside_unit(spec.pickup_position)) return "pickup_position";
    if (!(std::fabs(spec.output_gain) <= StringKeySpec::kMaxOutputGain)) return "output_gain";
    if (spec.substeps < 0 || spec.substeps > SubstepGroup<T>::kMaxSubsteps ||
        (spec.substeps > 0 && !spec.attach_to_board))
      return "substeps";
    if (!(hs.width_m >= 0.0) || !std::isfinite(hs.width_m)) return "hammer.width_m";
    const DamperKeySpec& ds = spec.damper;
    if (ds.has_damper && (!inside_unit(ds.position) || !(ds.width_m >= 0.0) || !std::isfinite(ds.width_m) ||
                          !finite_positive(ds.t60_s)))
      return "damper";
    for (int i = 0; i < spec.unison; ++i) {
      if (!std::isfinite(spec.detune_cents[i])) return "detune_cents";
      for (int pol = 0; pol < 2; ++pol) {
        const StringPhysics sp = polarized(spec, i, pol);
        if (!string_physics_valid(sp) || string_mode_count(sp, spec.fs) < 1) return "strings";
        // Everything that touches the string does so where it is wound (string_modes.hpp's rod), or inside
        // it.
        const double h = 0.5 * hs.width_m / sp.length_m;  // the hammer's span (set_span_port)
        if (!string_span_wound(sp, hs.strike_position, h)) return "hammer.width_m";
        const double hd = 0.5 * ds.width_m / sp.length_m;  // the felt's span (configure_damper)
        if (ds.has_damper && !string_span_wound(sp, ds.position, hd)) return "damper";
        if (!string_span_wound(sp, spec.pickup_position, 0.0)) return "pickup_position";
      }
    }
    if (spec.max_participants < 0 || spec.max_participants > rt::JobPlan::kMaxParticipants)
      return "max_participants";
    return nullptr;
  }

  /// Arena bytes init() needs for spec, or 0 when spec is invalid (invalid_field(spec)
  /// names a field; init() then returns invalid_argument without touching the arena).
  static std::size_t required_bytes(const StringKeySpec& spec) noexcept {
    if (invalid_field(spec) != nullptr) return 0;
    std::size_t b = ModalBank<T>::required_bytes(1, 1) * 2;
    for (int i = 0; i < spec.unison; ++i)
      for (int pol = 0; pol < 2; ++pol)
        b += CBString<T>::required_bytes(bank_modes(spec, i, pol), interior(spec));
    b += Cluster<T>::required_bytes(capacity(spec));
    const int damped_modes = spec.damper.ports() * total_modes(spec);
    if (spec.substeps > 0)
      b += Cluster<T>::required_bytes(fast_capacity(spec)) +
           SubstepGroup<T>::required_bytes(total_modes(spec), spec.substeps, damped_modes);
    if (spec.damper.has_damper) b += DamperDriver<T>::required_bytes(2 * spec.unison, 1) + Arena::kAlign;
    return b + 6 * Arena::kAlign;
  }

  StringKey() = default;
  /// Quiesces the executor bound to the key's cluster, if any (Cluster::quiesce), before any of the
  /// key goes: no worker is then inside a job function that reads it. Off the audio thread.
  ~StringKey() { cluster_.quiesce(); }

  /// Build the key in the arena. Off the audio thread. An invalid spec (invalid_field)
  /// returns invalid_argument before the arena or this key is touched; out_of_memory means
  /// the arena is too small, and leaves the key not ready(). But for a refused spec, an executor bound to
  /// the key's cluster is unbound first (Cluster::unbind_executor, which quiesces it: the key's parts are
  /// carved again before the cluster's init()), so a failed init() leaves no binding either: bind again
  /// after init().
  Status init(Arena& arena, const StringKeySpec& spec) noexcept {
    if (invalid_field(spec) != nullptr) return Status::invalid_argument;
    // No worker of a bound executor may be inside a job function while the parts are carved again
    // (cluster_job.hpp's "Who quiesces"): the board, hammer and strings come before the cluster.
    cluster_.unbind_executor();
    jobs_ = {};  // the binding's cap and last refusal go with it
    ready_ = false;
    caught_ = false;
    max_balance_error_ = 0.0;
    prev_gross_ = 0.0;
    for (int& c : contacts_) c = -1;
    spec_ = spec;
    const double fs = spec.fs;
    // Board: one mode at the segment port.
    if (Status s = board_.init(arena, 1, 1, fs); s != Status::ok) return s;
    ModeCoeffs bc;
    if (const Status s = design_physical_mode(spec.board.mass_kg, spec.board.resistance_kg_s,
                                              spec.board.stiffness_n_m, fs, bc);
        s != Status::ok)
      return s;
    board_.set_mode(0, bc);
    board_.set_weight(0, 0, 1.0);
    board_.prepare();
    // The hammer, the strings' modes and the contacts run at the fast rate K fs when the key is
    // sub-stepped (ADR-0002 6.2), at fs otherwise.
    const int K = spec.substeps;
    const double fs_fast = K > 0 ? K * fs : fs;
    // Hammer: rigid body.
    if (Status s = hammer_.init(arena, 1, 1, fs_fast); s != Status::ok) return s;
    ModeCoeffs hc;
    if (const Status s = design_rigid_body(spec.hammer.mass_kg, fs_fast, hc); s != Status::ok) return s;
    hammer_.set_mode(0, hc);
    hammer_.set_weight(0, 0, 1.0);
    hammer_.prepare();
    // Strings: vertical and horizontal polarization per unison string, the host rate's mode set;
    // with a damper, the felt's ports last (its weights and dashpot at the strings' own step: a
    // sub-stepped key's warping compensation is the sub-step's, configure_damper).
    const bool damped = spec.damper.has_damper;
    const int pi = interior(spec);
    const double pos[kInterior + 2] = {spec.hammer.strike_position, spec.pickup_position,
                                       spec.damper.position, spec.damper.position};
    for (int i = 0; i < spec.unison; ++i) {
      for (int pol = 0; pol < 2; ++pol) {
        const StringPhysics sp = polarized(spec, i, pol);
        CBString<T>& str = strings_[2 * i + pol];
        if (Status s = str.init(arena, bank_modes(spec, i, pol), pi, fs_fast); s != Status::ok) return s;
        const std::span<const double> places(pos, static_cast<std::size_t>(pi));
        if (Status s = configure_cb_string(str, sp, places, fs); s != Status::ok) return s;
        if (spec.hammer.width_m > 0.0)
          if (Status s = set_span_port(str, sp, 0, spec.hammer.strike_position, spec.hammer.width_m);
              s != Status::ok)
            return s;
        c_full_[2 * i + pol] = 0.0;
        if (damped) {
          c_full_[2 * i + pol] =
              damper_c_for_t60(sp, spec.damper.position, spec.damper.width_m, spec.damper.t60_s);
          if (Status s = configure_damper(str, sp, kDamperPort, spec.damper, c_full_[2 * i + pol],
                                          spec.damper.two_points);
              s != Status::ok)
            return s;
        }
      }
    }
    if (Status s = cluster_.init(arena, capacity(spec), fs); s != Status::ok) return s;
    ib_ = cluster_.add_bank(&board_);
    const int host = spec.attach_to_board ? ib_ : -1;
    const double wh = std::sqrt(spec.horizontal_admittance_factor);
    const double theta = hammer_tilt_rad(spec.hammer.horizontal_fraction);
    // The contacts live in the cluster of the hammer: the fast cluster of a sub-stepped key.
    Cluster<T>& cc = K > 0 ? fast_ : cluster_;
    if (K > 0) {
      if (Status s = fast_.init(arena, fast_capacity(spec), fs_fast); s != Status::ok) return s;
      if (Status s =
              group_.init(arena, &fast_, K, total_modes(spec), spec.damper.ports() * total_modes(spec));
          s != Status::ok)
        return s;
    }
    ih_ = cc.add_bank(&hammer_);
    const int ph = cc.bank_port(ih_, 0);
    const int gi = K > 0 ? cluster_.add_substep_group(&group_) : -1;
    for (int i = 0; i < spec.unison; ++i) {
      int sv = -1;
      int sh = -1;
      if (K > 0) {  // unattached in the fast cluster; their boundaries on the board at the host rate
        sv = fast_.add_string(&strings_[2 * i]);
        sh = fast_.add_string(&strings_[2 * i + 1]);
        outer_[2 * i] = cluster_.add_substep_string(gi, sv, host, 0, 1.0);
        outer_[2 * i + 1] = cluster_.add_substep_string(gi, sh, host, 0, wh);
        if (outer_[2 * i] < 0 || outer_[2 * i + 1] < 0) return Status::out_of_memory;
      } else {
        sv = cluster_.add_string(&strings_[2 * i], host, 0, 1.0);
        sh = cluster_.add_string(&strings_[2 * i + 1], host, 0, wh);
        outer_[2 * i] = sv;
        outer_[2 * i + 1] = sh;
      }
      const Term row[3] = {
          {ph, 1.0}, {cc.string_port(sv, 0), -std::cos(theta)}, {cc.string_port(sh, 0), -std::sin(theta)}};
      // The felt law was validated above, so only a full contact table fails here.
      contacts_[i] = cc.add_contact(row, spec.hammer.felt_law());
      if (contacts_[i] < 0) return Status::out_of_memory;
    }
    // One damper on every string, through the host cluster's commit hook (without a damper, an
    // empty driver and no hook: a key initialized again forgets the last one's).
    if (Status s = driver_.init(arena, cluster_, damped ? 2 * spec.unison : 0, damped ? 1 : 0);
        s != Status::ok)
      return s;
    cluster_.set_string_commit_hook(nullptr, nullptr);
    if (damped) {
      for (int s = 0; s < 2 * spec.unison; ++s)
        if (Status st = driver_.add_string(0, outer_[s], &strings_[s], c_full_[s]); st != Status::ok)
          return st;
      driver_.attach();
    }
    if (Status s = cluster_.prepare(); s != Status::ok) return s;  // prepares the fast cluster too
    for (int i = 0; i < spec.unison; ++i)
      cc.set_contact_compression(contacts_[i], -spec.hammer.catch_distance_m);
    ready_ = true;
    return Status::ok;
  }

  /// Throw the hammer at the strings with speed v [m/s]. All unison contacts share one
  /// rigid hammer (d_i = x_H - y_i at string i's strike point), so the throw moves that
  /// hammer: every d_i shifts by the same amount, and the nearest string ends a gap of two
  /// samples of travel above it, so the first contact step has a zero force at its start.
  /// Strings still ringing at other heights keep their offsets (from rest, all d_i are
  /// equal and each ends at -gap). Audio thread (note-on). Returns false and changes
  /// nothing when the key is not ready() or speed_mps is not in (0, HammerSpec::kMaxSpeedMps].
  bool strike(double speed_mps) noexcept BDSM_NONBLOCKING {
    if (!ready_ || !positive_at_most(speed_mps, HammerSpec::kMaxSpeedMps)) return false;
    const double gap = 2.0 * speed_mps / spec_.fs;
    double dmax = -std::numeric_limits<double>::infinity();
    Cluster<T>& cc = contact_cluster();
    for (int i = 0; i < spec_.unison; ++i) dmax = std::fmax(dmax, cc.contact_state(contacts_[i]).compression);
    for (int i = 0; i < spec_.unison; ++i) {
      const double d = cc.contact_state(contacts_[i]).compression;
      cc.set_contact_compression(contacts_[i], d - dmax - gap);
    }
    hammer_.set_state(0, 0.0, speed_mps);
    caught_ = false;
    return true;
  }
  /// strike() at the hammer speed of a MIDI velocity (HammerSpec::speed_for_velocity). A
  /// valid spec maps every velocity in [0, 127] to a speed between v_min and v_max, which
  /// strike() takes; outside that range the curve extrapolates, and a speed past
  /// kMaxSpeedMps strikes nothing.
  bool strike_velocity(double midi_velocity) noexcept BDSM_NONBLOCKING {
    return strike(spec_.hammer.speed_for_velocity(midi_velocity));
  }

  /// Render n samples into out (nullable) and the telemetry buffers (nullable). A key that
  /// is not ready() renders silence into out and leaves the telemetry untouched.
  ///
  /// Per sample: the energy before the step (with Audit: sample_energy), the cluster's step, the
  /// catch (catch_hammers), then the output, the balance and the telemetry (end_sample). obs
  /// (nullable; the default NoSampleObserver sees nothing, at no cost) sees each sample
  /// (assembly_process.hpp): begin_sample(k, Audit) before its step, stepped(k, Audit) after its catch (an
  /// observer that has it), end_sample(k, Audit, y) after its telemetry, y the output in double before
  /// its cast (one value; computed for an observer even where out is null). A key that is not ready()
  /// calls no observer. Real-time safe; on the audio thread, or on the participant that steps the key whole
  /// in a job of several clusters (join_whole).
  ///
  /// Through jobs: with an executor bound to the key (bind_executor), the samples run as the cluster's
  /// jobs (run_jobs: each to the next control tick at most), the same per-sample work in the job's
  /// hooks (JobHooks), with the same bits; the caller opens the executor's block around the call. A
  /// job refused runs nothing, and the rest of the call runs serially (last_job_status()).
  template <bool Audit = false, class Observer = NoSampleObserver>
  void process(float* out, int n, const KeyTelemetry* tel = nullptr,
               Observer* obs = nullptr) noexcept BDSM_NONBLOCKING {
    if (!ready_) {
      if (out != nullptr)
        for (int k = 0; k < n; ++k) out[k] = 0.0f;
      return;
    }
    int k = 0;
    if (cluster_.executor_bound_with(&hooks_)) {
      hooks_.out = out;
      hooks_.tel = tel;
      hooks_.obs = SampleObserverRef::of(obs);
      k = run_jobs<Audit>(cluster_, hooks_, n, jobs_);
    }
    for (; k < n; ++k) {
      [[maybe_unused]] const double e0 = sample_energy<Audit>();  // read only by the audit
      observe_begin(obs, k, Audit);
      cluster_.template step<Audit>();
      const double caught = catch_hammers();
      observe_stepped(obs, k, Audit);
      end_sample<Audit>(out, k, tel, e0, caught, obs);
    }
  }

  // -- The job path: the key's process() through its cluster's jobs -----------------------------------------
  // Off the audio thread: bind_executor, unbind_executor. Between process() calls: set_job_participants.
  // assembly_process.hpp's "Through jobs" says what a job of the key runs.

  /// Bind `executor` to the key's cluster (Cluster::bind_executor) with the key's hooks: process() then
  /// runs its samples as the cluster's jobs on it, each job with the executor's max_participants() at
  /// most (set_job_participants). Refused, changing nothing: not_ready if the key is not ready();
  /// otherwise as Cluster::bind_executor refuses (an executor above StringKeySpec::max_participants,
  /// SerialSync on more than one participant). A sub-stepped key's fast cluster is its cluster's, and
  /// steps inside its jobs. init() unbinds: bind again after it. The executor must outlive the binding
  /// (unbind_executor, init(), or the key's end). Off the audio thread (it quiesces the executor bound
  /// before).
  template <rt::WaitPolicy Wait>
  Status bind_executor(rt::Executor& executor) noexcept {
    if (!ready_) return Status::not_ready;
    return bind_assembly<Wait>(cluster_, executor, &hooks_, jobs_);
  }
  /// Forget the binding (Cluster::unbind_executor, after the executor's quiesce): process() steps
  /// serially again. Off the audio thread.
  void unbind_executor() noexcept { cluster_.unbind_executor(); }
  /// process() runs through jobs: an executor is bound to the key's cluster with the key's hooks.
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

  /// The objects join and join_whole declare to a job (MultiClusterJob::Capacity::objects): none, since every
  /// part of the key is its cluster's.
  static constexpr int kJobObjects = 0;
  /// List the key's cluster in `job` as stepped per sample, with the key's hooks (MultiClusterJob::
  /// add_cluster). Its index there, or -1: a key not ready(), and as add_cluster refuses. The job's samples
  /// go nowhere until the first open_job. The key must outlive its membership; init(), unbind_executor() and
  /// the key's end dissolve the job.
  int join(MultiClusterJob<T>& job) noexcept {
    const int index = ready_ ? job.add_cluster(cluster_, &hooks_) : -1;
    if (index >= 0) open_job(nullptr);  // the buffers of the last process() call through jobs may be gone
    return index;
  }
  /// List it in `job` as stepped whole by `unit`, the caller's, whose run<Audit>(n) calls process<Audit> for
  /// the job's n samples (MultiClusterJob::add_whole). False: a key not ready(), and as add_whole refuses.
  template <WholeJobUnit Unit>
  bool join_whole(MultiClusterJob<T>& job, Unit* unit) noexcept {
    return ready_ && job.add_whole(cluster_, unit);
  }
  /// The key is stepped per sample in a job of several clusters (join()).
  [[nodiscard]] bool joined() const noexcept { return cluster_.joined_with(&hooks_); }
  /// The buffers, telemetry and observer of the next jobs of the job the key has joined, as process()'s
  /// arguments of those names, index 0 the job's first sample: call it before each run_job whose samples go
  /// somewhere new. The observer sees the job's samples from the participant that drives the key. Real-time
  /// safe.
  template <class Observer = NoSampleObserver>
  void open_job(float* out, const KeyTelemetry* tel = nullptr,
                Observer* obs = nullptr) noexcept BDSM_NONBLOCKING {
    hooks_.out = out;
    hooks_.tel = tel;
    hooks_.obs = SampleObserverRef::of(obs);
    hooks_.base = 0;
  }

  // ---------------------------------------------------------------- queries
  // The parts these return (the clusters, the strings, the board, ...) are those of a key that is ready():
  // after an init() that failed they may still stand on what the last one carved.

  [[nodiscard]] bool ready() const noexcept { return ready_; }
  [[nodiscard]] const StringKeySpec& spec() const noexcept { return spec_; }
  /// The cluster's stored energy (the strings, the hammer, the board's mode) [J] (0 when not ready()).
  [[nodiscard]] double energy() const noexcept { return ready_ ? cluster_.energy() : 0.0; }
  [[nodiscard]] std::uint64_t newton_failures() const noexcept { return cluster_.newton_failures(); }
  [[nodiscard]] std::uint64_t newton_iterations() const noexcept {
    return cluster_.newton_iterations() + (spec_.substeps > 0 ? fast_.newton_iterations() : 0);
  }
  [[nodiscard]] double max_balance_error() const noexcept { return max_balance_error_; }
  /// Partials per polarization of unison string i (the added one, which nobody hears, is not counted); 0 when
  /// i is outside [0, spec().unison) or the key is not ready().
  [[nodiscard]] int string_modes(int i) const noexcept {
    if (!ready_ || !in_unison(i)) return 0;
    const CBString<T>& s = strings_[2 * i];
    return s.bank().modes() - (s.added_steps() > 0 ? 1 : 0);
  }
  /// Precondition: 0 <= unison_index < spec().unison, polarization 0 (vertical) or 1.
  [[nodiscard]] const CBString<T>& string(int unison_index, int polarization) const noexcept {
    return strings_[2 * unison_index + polarization];
  }
  [[nodiscard]] const ModalBank<T>& hammer() const noexcept { return hammer_; }
  [[nodiscard]] const ModalBank<T>& board() const noexcept { return board_; }
  /// The key's damper (spec().damper.has_damper; without one, a driver with no damper): damper 0
  /// acts on every string, cluster string 2 i + polarization. set_engagement(0, e) stages c =
  /// e c_full for the next control tick, lift_now(0) lifts it at once (B5, at a note-on sample,
  /// before strike()); full(s) is string s's c_full. Audio thread, as DamperDriver says.
  [[nodiscard]] DamperDriver<T>& damper() noexcept { return driver_; }
  [[nodiscard]] const DamperDriver<T>& damper() const noexcept { return driver_; }
  [[nodiscard]] const Cluster<T>& cluster() const noexcept { return cluster_; }
  /// The cluster that holds the hammer and the contacts: cluster() at the host rate, the fast
  /// cluster of a sub-stepped key (spec().substeps > 0; its group is cluster().substep_group(0)).
  /// A fast cluster is cluster()'s (Cluster::add_substep_group): init() prepares it through
  /// cluster(), whose host update service commits the strings (the key's damper()), so the fast
  /// cluster's configuration calls (init(), the add_ calls, set_string_runs), its own prepare(),
  /// set_string_impedance, stage_string_update and update_string_impedances refuse, changing
  /// nothing, until this key's next init(). Use it for the contacts: their states, laws and
  /// telemetry, and for known efforts on the hammer (every sub-step of the next host step).
  [[nodiscard]] const Cluster<T>& contact_cluster() const noexcept {
    return spec_.substeps > 0 ? fast_ : cluster_;
  }
  [[nodiscard]] Cluster<T>& contact_cluster() noexcept { return spec_.substeps > 0 ? fast_ : cluster_; }
  /// A sub-stepped key's group (spec().substeps > 0: cluster().substep_group(0)), for its testing
  /// aids (SubstepGroup::set_explicit_reference).
  [[nodiscard]] SubstepGroup<T>& substep_group() noexcept { return group_; }
  /// contact_cluster()'s contact of unison string i, or -1 when i is outside [0, spec().unison).
  [[nodiscard]] int contact_id(int unison_index) const noexcept {
    return in_unison(unison_index) ? contacts_[unison_index] : -1;
  }

  /// The string physics of unison string i after detuning: retensioned so that its stiff
  /// first partial moves by detune_cents[i] (string_detuned). For i outside
  /// [0, kMaxUnison) there is no string: the result has a NaN tension, keeps no mode and
  /// is rejected.
  static StringPhysics tuned(const StringKeySpec& spec, int i) noexcept {
    if (i < 0 || i >= kMaxUnison) {
      StringPhysics none;
      none.tension_n = std::numeric_limits<double>::quiet_NaN();
      return none;
    }
    return string_detuned(spec.strings[i], spec.detune_cents[i]);
  }
  /// ... and of its polarization (0 vertical, 1 horizontal: first partial a further
  /// polarization_detune_cents up).
  static StringPhysics polarized(const StringKeySpec& spec, int i, int pol) noexcept {
    const StringPhysics sp = tuned(spec, i);
    return pol == 1 ? string_detuned(sp, spec.polarization_detune_cents) : sp;
  }
  /// The modes of its bank: the partials below the limits and, with spec.added_partial, the added one.
  static int bank_modes(const StringKeySpec& spec, int i, int pol) noexcept {
    const StringPhysics sp = polarized(spec, i, pol);
    return spec.added_partial ? string_bank_modes(sp, spec.fs) : string_mode_count(sp, spec.fs);
  }

 private:
  friend struct ClusterTestAccess;

  static bool finite_positive(double x) noexcept { return std::isfinite(x) && x > 0.0; }
  /// x in (0, hi]: false for NaN and infinity as well.
  static bool positive_at_most(double x, double hi) noexcept BDSM_NONBLOCKING { return x > 0.0 && x <= hi; }
  static bool inside_unit(double x) noexcept { return x > 0.0 && x < 1.0; }
  // spec_.unison <= kMaxUnison always holds; the explicit bound lets compilers prove the
  // array accesses in range (gcc -Warray-bounds).
  [[nodiscard]] bool in_unison(int i) const noexcept { return i >= 0 && i < kMaxUnison && i < spec_.unison; }
  // Interior ports of each string: hammer and pickup, and the damper's felt with one.
  static int interior(const StringKeySpec& spec) noexcept { return kInterior + spec.damper.ports(); }

  static Cluster<T>::Capacity capacity(const StringKeySpec& spec) noexcept {
    typename Cluster<T>::Capacity cap;
    const bool sub = spec.substeps > 0;  // the hammer and the contacts then live in the fast cluster
    cap.banks = sub ? 1 : 2;
    cap.strings = 2 * spec.unison;
    cap.ports = sub ? 0 : 1 + 2 * spec.unison;
    cap.junctions = 0;
    cap.contacts = sub ? 0 : spec.unison;
    cap.terms = sub ? 0 : 3 * spec.unison;
    cap.host_ports = 1;
    cap.substep_groups = sub ? 1 : 0;
    cap.max_participants = spec.max_participants;
    return cap;
  }
  // The fast cluster of a sub-stepped key: the hammer, the strings unattached, the contacts.
  static Cluster<T>::Capacity fast_capacity(const StringKeySpec& spec) noexcept {
    typename Cluster<T>::Capacity cap;
    cap.banks = 1;
    cap.strings = 2 * spec.unison;
    cap.ports = 1 + 2 * spec.unison;
    cap.junctions = 0;
    cap.contacts = spec.unison;
    cap.terms = 3 * spec.unison;
    cap.host_ports = 0;
    return cap;
  }
  static int total_modes(const StringKeySpec& spec) noexcept {
    int n = 0;
    for (int i = 0; i < spec.unison; ++i)
      for (int pol = 0; pol < 2; ++pol) n += bank_modes(spec, i, pol);
    return n;
  }

  // -- The per-sample work around the cluster's step --------------------------------------------------------
  // process() runs, per sample: sample_energy (with Audit), the cluster's step, catch_hammers, then
  // end_sample (the output, the balance and the telemetry). Each is a function so that every caller
  // runs the same statements in the same order; real-time safe, allocating nothing. They run where the key
  // is stepped: the audio thread, or in a job of several clusters the participant that claimed it.

  /// The stored energy before the sample's step [J], which the audited balance needs: the cluster's
  /// energy() (its banks, strings, group and contacts) with Audit, 0 without (not read).
  template <bool Audit>
  [[nodiscard]] double sample_energy() const noexcept BDSM_NONBLOCKING {
    if constexpr (Audit) {
      return cluster_.energy();
    } else {
      return 0.0;
    }
  }

  /// The catch after the step (catch_hammer): the kinetic energy of the hammer if it is caught this
  /// sample [J], else 0, which the balance books as dissipated.
  [[nodiscard]] double catch_hammers() noexcept BDSM_NONBLOCKING {
    double caught = 0.0;
    catch_hammer(caught);
    return caught;
  }

  /// The audited balance of the sample just stepped (process<true>): the error of E+ - E = ext_work -
  /// dissipated - caught + parametric_work, relative to the step's scale max(E, E+, |ext_work| +
  /// dissipated + caught, this and the last sample's gross work, 1e-30), into max_balance_error_; the
  /// gross work carried to the next sample (prev_gross_). e0 is sample_energy<true>(), caught
  /// catch_hammers()'s. Returns the relative error (the telemetry's balance_error).
  double balance(double e0, double caught) noexcept BDSM_NONBLOCKING {
    const double e1 = cluster_.energy();
    const ClusterAudit& au = cluster_.last_audit();
    const double err = (e1 - e0) - (au.ext_work - au.dissipated - caught + au.parametric_work);
    const double denom =
        std::fmax(std::fmax(std::fmax(e0, e1), std::fabs(au.ext_work) + au.dissipated + caught),
                  std::fmax(std::fmax(au.gross_work, prev_gross_), 1e-30));
    prev_gross_ = au.gross_work;
    const double rel = std::fabs(err) / denom;
    max_balance_error_ = std::fmax(max_balance_error_, rel);
    return rel;
  }

  /// The sample's work after its step and catch, in process()'s order: the output in double (the
  /// board's velocity at the segment times output_gain; computed where out is not null or obs
  /// observes) cast into out[k]; with Audit the balance (e0 and caught as balance() takes them) and
  /// its error into tel's balance_error[k]; the telemetry's sample k (write_telemetry); then
  /// obs->end_sample(k, Audit, {output}).
  template <bool Audit, class Observer>
  void end_sample(float* out, int k, const KeyTelemetry* tel, [[maybe_unused]] double e0,
                  [[maybe_unused]] double caught, Observer* obs) noexcept BDSM_NONBLOCKING {
    const double vb = board_.flow_end(0);
    const bool observed = observing(obs);
    double y = 0.0;
    if (out != nullptr || observed) {
      y = spec_.output_gain * vb;
      if (out != nullptr) out[k] = static_cast<float>(y);
    }
    if constexpr (Audit) {
      const double rel = balance(e0, caught);
      if (tel != nullptr && tel->balance_error != nullptr) tel->balance_error[k] = rel;
    }
    if (tel != nullptr) write_telemetry(*tel, k, vb);
    if (observed) obs->end_sample(k, Audit, std::span<const double>(&y, 1));
  }

  /// The key's hooks in its cluster's job (Cluster::bind_executor's Hooks; cluster_job.hpp calls them
  /// on the driver around each sample): the serial loop's per-sample work, around the job's sample
  /// instead of step(). process() sets the call's output, telemetry, observer and (run_jobs) the job's
  /// first sample's index in the call, or open_job a job's of several clusters; the energy before the step
  /// and the caught energy pass from one hook to the next as the loop's locals do.
  struct JobHooks {
    StringKey* key = nullptr;           ///< the key (set where the key is made)
    float* out = nullptr;               ///< the process() call's output, or null
    const KeyTelemetry* tel = nullptr;  ///< its telemetry, or null
    int base = 0;                       ///< the call's index of the running job's first sample
    SampleObserverRef obs{};            ///< the call's observer, or none
    double e0 = 0.0;                    ///< the sample's energy before its step (with Audit)
    double caught = 0.0;                ///< the energy the sample's catch booked

    /// Before the sample (before its host update and clock): the audit's energy, the observer's begin.
    template <bool Audit>
    void at_sample_begin(int sample) noexcept BDSM_NONBLOCKING {
      e0 = key->template sample_energy<Audit>();
      observe_begin(&obs, base + sample, Audit);
    }
    /// After the sample's commit and tick: the catch.
    template <bool Audit>
    void after_tail(int /*sample*/) noexcept BDSM_NONBLOCKING {
      caught = key->catch_hammers();
    }
    /// Then the observer's stepped, the output, the balance, the telemetry and the observer's end
    /// (end_sample).
    template <bool Audit>
    void at_sample_end(int sample) noexcept BDSM_NONBLOCKING {
      obs.stepped(base + sample, Audit);
      key->template end_sample<Audit>(out, base + sample, tel, e0, caught, &obs);
    }
  };

  // The backcheck: once every contact is open by more than catch_distance and the
  // hammer moves away, it is caught (its kinetic energy is reported as dissipated).
  void catch_hammer(double& dissipated) noexcept BDSM_NONBLOCKING {
    if (caught_) return;
    const double v = hammer_.velocity(0);
    if (v >= 0.0) return;
    for (int i = 0; i < spec_.unison; ++i)
      if (contact_cluster().contact_state(contacts_[i]).compression > -spec_.hammer.catch_distance_m) return;
    dissipated = 0.5 * spec_.hammer.mass_kg * v * v;
    hammer_.set_state(0, 0.0, 0.0);
    caught_ = true;
  }

  void write_telemetry(const KeyTelemetry& t, int k, double vb) const noexcept BDSM_NONBLOCKING {
    double force = 0.0;
    double comp = -1e9;
    double iters = 0.0;
    for (int i = 0; i < spec_.unison; ++i) {
      const ContactState& cs = contact_cluster().contact_state(contacts_[i]);
      force +=
          spec_.substeps > 0 ? group_.mean_force(contacts_[i]) : cs.force;  // a step mean when sub-stepped
      comp = std::fmax(comp, cs.compression);
      iters += cs.iterations;
    }
    if (t.force != nullptr) t.force[k] = static_cast<float>(force);
    if (t.compression != nullptr) t.compression[k] = static_cast<float>(comp);
    if (t.iterations != nullptr) t.iterations[k] = static_cast<float>(iters);
    if (t.hammer_velocity != nullptr) t.hammer_velocity[k] = static_cast<float>(hammer_.velocity(0));
    if (t.board_velocity != nullptr) t.board_velocity[k] = static_cast<float>(vb);
    if (t.bridge_force != nullptr) {
      const double wh = std::sqrt(spec_.horizontal_admittance_factor);
      double fb = 0.0;
      for (int s = 0; s < 2 * spec_.unison; ++s)
        fb = fmadd(-(s % 2 == 0 ? 1.0 : wh), cluster_.string_reaction(s), fb);
      t.bridge_force[k] = static_cast<float>(fb);
    }
    if (t.pickup != nullptr) t.pickup[k] = static_cast<float>(strings_[0].flow_end(1));
    if (t.energy != nullptr) t.energy[k] = cluster_.energy();
  }

  StringKeySpec spec_;
  ModalBank<T> board_;
  ModalBank<T> hammer_;
  CBString<T> strings_[2 * kMaxUnison];
  Cluster<T> cluster_;
  int contacts_[kMaxUnison] = {-1, -1, -1};
  int ib_ = -1;
  int ih_ = -1;
  bool ready_ = false;
  bool caught_ = false;
  double max_balance_error_ = 0.0;
  double prev_gross_ = 0.0;
  // A sub-stepped key's fast side (spec_.substeps > 0), last: the host-rate path's members stay together.
  Cluster<T> fast_;
  SubstepGroup<T> group_;
  // The damper (spec_.damper.has_damper): each string's cluster index and full coefficient.
  DamperDriver<T> driver_;
  int outer_[2 * kMaxUnison] = {-1, -1, -1, -1, -1, -1};
  double c_full_[2 * kMaxUnison] = {};
  // The job path, last: the serial path's members stay where they were.
  JobHooks hooks_{this};  ///< the key's hooks in its cluster's jobs (bind_executor binds them)
  AssemblyJobs jobs_;     ///< each job's cap and the last refusal (bind_executor, set_job_participants)
};

}  // namespace bdsm
