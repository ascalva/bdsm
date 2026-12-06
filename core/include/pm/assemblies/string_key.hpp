#pragma once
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

#include "pm/assemblies/bridge.hpp"
#include "pm/config.hpp"
#include "pm/fp.hpp"
#include "pm/junctions/cluster.hpp"
#include "pm/junctions/contact.hpp"
#include "pm/resonators/cb_string.hpp"
#include "pm/resonators/modal_bank.hpp"
#include "pm/resonators/string_modes.hpp"
#include "pm/rt/arena.hpp"

namespace pm {

struct HammerSpec {
  /// Fastest hammer [m/s] a key takes: StringKey::invalid_field refuses a v_min_mps or
  /// v_max_mps above it and strike() a faster throw. Real hammers stay below about 7 m/s;
  /// a 1e50 m/s throw rendered non-finite output that a normal restrike did not clear.
  static constexpr double kMaxSpeedMps = 100.0;

  double mass_kg = 8.0e-3;
  double felt_force_1mm_n = 130.0;  ///< felt force at 1 mm compression (sets k with alpha)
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
  /// not marked PM_NONBLOCKING: the attribute is part of a clang function type, and pybind11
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
  static constexpr int kInterior = 2;  // hammer port, pickup port

  /// The first field of spec that init() rejects, as a short name ("unison", "fs",
  /// "hammer.felt", "strings", ...), or nullptr when spec is valid. Off the audio thread.
  /// Besides finiteness and sign it bounds the magnitudes that rendered NaN when finite but
  /// absurd: fs <= StringKeySpec::kMaxFsHz, both hammer speeds <= HammerSpec::kMaxSpeedMps,
  /// board mass >= LumpedBoardSpec::kMinMassKg, horizontal_admittance_factor <=
  /// StringKeySpec::kMaxHorizontalAdmittanceFactor, |output_gain| <= StringKeySpec::kMaxOutputGain.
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
    for (int i = 0; i < spec.unison; ++i) {
      if (!std::isfinite(spec.detune_cents[i])) return "detune_cents";
      for (int pol = 0; pol < 2; ++pol) {
        const StringPhysics sp = polarized(spec, i, pol);
        if (!string_physics_valid(sp) || string_mode_count(sp, spec.fs) < 1) return "strings";
        const double h = 0.5 * hs.width_m / sp.length_m;  // the hammer's span (set_span_port)
        if (!(hs.strike_position - h > 0.0) || !(hs.strike_position + h < 1.0)) return "hammer.width_m";
      }
    }
    return nullptr;
  }

  /// Arena bytes init() needs for spec, or 0 when spec is invalid (invalid_field(spec)
  /// names a field; init() then returns invalid_argument without touching the arena).
  static std::size_t required_bytes(const StringKeySpec& spec) noexcept {
    if (invalid_field(spec) != nullptr) return 0;
    std::size_t b = ModalBank<T>::required_bytes(1, 1) * 2;
    for (int i = 0; i < spec.unison; ++i)
      for (int pol = 0; pol < 2; ++pol)
        b += CBString<T>::required_bytes(string_mode_count(polarized(spec, i, pol), spec.fs), kInterior);
    b += Cluster<T>::required_bytes(capacity(spec));
    if (spec.substeps > 0)
      b += Cluster<T>::required_bytes(fast_capacity(spec)) +
           SubstepGroup<T>::required_bytes(total_modes(spec), spec.substeps);
    return b + 6 * Arena::kAlign;
  }

  /// Build the key in the arena. Off the audio thread. An invalid spec (invalid_field)
  /// returns invalid_argument before the arena or this key is touched; out_of_memory means
  /// the arena is too small, and leaves the key not ready().
  Status init(Arena& arena, const StringKeySpec& spec) noexcept {
    if (invalid_field(spec) != nullptr) return Status::invalid_argument;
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
    // Strings: vertical and horizontal polarization per unison string, the host rate's mode set.
    const double pos[kInterior] = {spec.hammer.strike_position, spec.pickup_position};
    for (int i = 0; i < spec.unison; ++i) {
      for (int pol = 0; pol < 2; ++pol) {
        const StringPhysics sp = polarized(spec, i, pol);
        CBString<T>& str = strings_[2 * i + pol];
        if (Status s = str.init(arena, string_mode_count(sp, fs), kInterior, fs_fast); s != Status::ok)
          return s;
        if (Status s = configure_cb_string(str, sp, pos); s != Status::ok) return s;
        if (spec.hammer.width_m > 0.0)
          if (Status s = set_span_port(str, sp, 0, spec.hammer.strike_position, spec.hammer.width_m);
              s != Status::ok)
            return s;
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
      if (Status s = group_.init(arena, &fast_, K, total_modes(spec)); s != Status::ok) return s;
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
        if (cluster_.add_substep_string(gi, sv, host, 0, 1.0) < 0 ||
            cluster_.add_substep_string(gi, sh, host, 0, wh) < 0)
          return Status::out_of_memory;
      } else {
        sv = cluster_.add_string(&strings_[2 * i], host, 0, 1.0);
        sh = cluster_.add_string(&strings_[2 * i + 1], host, 0, wh);
      }
      const Term row[3] = {
          {ph, 1.0}, {cc.string_port(sv, 0), -std::cos(theta)}, {cc.string_port(sh, 0), -std::sin(theta)}};
      // The felt law was validated above, so only a full contact table fails here.
      contacts_[i] = cc.add_contact(row, spec.hammer.felt_law());
      if (contacts_[i] < 0) return Status::out_of_memory;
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
  bool strike(double speed_mps) noexcept PM_NONBLOCKING {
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
  bool strike_velocity(double midi_velocity) noexcept PM_NONBLOCKING {
    return strike(spec_.hammer.speed_for_velocity(midi_velocity));
  }

  /// Render n samples into out (nullable) and the telemetry buffers (nullable). A key that
  /// is not ready() renders silence into out and leaves the telemetry untouched.
  template <bool Audit = false>
  void process(float* out, int n, const KeyTelemetry* tel = nullptr) noexcept PM_NONBLOCKING {
    if (!ready_) {
      if (out != nullptr)
        for (int k = 0; k < n; ++k) out[k] = 0.0f;
      return;
    }
    for (int k = 0; k < n; ++k) {
      [[maybe_unused]] double e0 = 0.0;  // read only by the audit
      if constexpr (Audit) e0 = cluster_.energy();
      cluster_.template step<Audit>();
      double caught = 0.0;
      catch_hammer(caught);
      const double vb = board_.flow_end(0);
      if (out != nullptr) out[k] = static_cast<float>(spec_.output_gain * vb);
      if constexpr (Audit) {
        const double e1 = cluster_.energy();
        const ClusterAudit& au = cluster_.last_audit();
        const double err = (e1 - e0) - (au.ext_work - au.dissipated - caught);
        const double denom =
            std::fmax(std::fmax(std::fmax(e0, e1), std::fabs(au.ext_work) + au.dissipated + caught),
                      std::fmax(std::fmax(au.gross_work, prev_gross_), 1e-30));
        prev_gross_ = au.gross_work;
        const double rel = std::fabs(err) / denom;
        max_balance_error_ = std::fmax(max_balance_error_, rel);
        if (tel != nullptr && tel->balance_error != nullptr) tel->balance_error[k] = rel;
      }
      if (tel != nullptr) write_telemetry(*tel, k, vb);
    }
  }

  // ---------------------------------------------------------------- queries

  [[nodiscard]] bool ready() const noexcept { return ready_; }
  [[nodiscard]] const StringKeySpec& spec() const noexcept { return spec_; }
  [[nodiscard]] double energy() const noexcept { return cluster_.energy(); }
  [[nodiscard]] std::uint64_t newton_failures() const noexcept { return cluster_.newton_failures(); }
  [[nodiscard]] std::uint64_t newton_iterations() const noexcept {
    return cluster_.newton_iterations() + (spec_.substeps > 0 ? fast_.newton_iterations() : 0);
  }
  [[nodiscard]] double max_balance_error() const noexcept { return max_balance_error_; }
  /// Modes per polarization of unison string i; 0 when i is outside [0, spec().unison) or
  /// the key is not ready().
  [[nodiscard]] int string_modes(int i) const noexcept {
    return (ready_ && in_unison(i)) ? strings_[2 * i].bank().modes() : 0;
  }
  /// Precondition: 0 <= unison_index < spec().unison, polarization 0 (vertical) or 1.
  [[nodiscard]] const CBString<T>& string(int unison_index, int polarization) const noexcept {
    return strings_[2 * unison_index + polarization];
  }
  [[nodiscard]] const ModalBank<T>& hammer() const noexcept { return hammer_; }
  [[nodiscard]] const ModalBank<T>& board() const noexcept { return board_; }
  [[nodiscard]] const Cluster<T>& cluster() const noexcept { return cluster_; }
  /// The cluster that holds the hammer and the contacts: cluster() at the host rate, the fast
  /// cluster of a sub-stepped key (spec().substeps > 0; its group is cluster().substep_group(0)).
  [[nodiscard]] const Cluster<T>& contact_cluster() const noexcept {
    return spec_.substeps > 0 ? fast_ : cluster_;
  }
  [[nodiscard]] Cluster<T>& contact_cluster() noexcept { return spec_.substeps > 0 ? fast_ : cluster_; }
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

 private:
  static bool finite_positive(double x) noexcept { return std::isfinite(x) && x > 0.0; }
  /// x in (0, hi]: false for NaN and infinity as well.
  static bool positive_at_most(double x, double hi) noexcept PM_NONBLOCKING { return x > 0.0 && x <= hi; }
  static bool inside_unit(double x) noexcept { return x > 0.0 && x < 1.0; }
  // spec_.unison <= kMaxUnison always holds; the explicit bound lets compilers prove the
  // array accesses in range (gcc -Warray-bounds).
  [[nodiscard]] bool in_unison(int i) const noexcept { return i >= 0 && i < kMaxUnison && i < spec_.unison; }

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
      for (int pol = 0; pol < 2; ++pol) n += string_mode_count(polarized(spec, i, pol), spec.fs);
    return n;
  }

  // The backcheck: once every contact is open by more than catch_distance and the
  // hammer moves away, it is caught (its kinetic energy is reported as dissipated).
  void catch_hammer(double& dissipated) noexcept PM_NONBLOCKING {
    if (caught_) return;
    const double v = hammer_.velocity(0);
    if (v >= 0.0) return;
    for (int i = 0; i < spec_.unison; ++i)
      if (contact_cluster().contact_state(contacts_[i]).compression > -spec_.hammer.catch_distance_m) return;
    dissipated = 0.5 * spec_.hammer.mass_kg * v * v;
    hammer_.set_state(0, 0.0, 0.0);
    caught_ = true;
  }

  void write_telemetry(const KeyTelemetry& t, int k, double vb) const noexcept PM_NONBLOCKING {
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
};

}  // namespace pm
