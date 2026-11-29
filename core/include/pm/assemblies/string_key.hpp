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

#include "pm/config.hpp"
#include "pm/junctions/cluster.hpp"
#include "pm/junctions/contact.hpp"
#include "pm/resonators/cb_string.hpp"
#include "pm/resonators/modal_bank.hpp"
#include "pm/resonators/string_modes.hpp"
#include "pm/rt/arena.hpp"

namespace pm {

struct HammerSpec {
  double mass_kg = 8.0e-3;
  double felt_force_1mm_n = 130.0;    ///< felt force at 1 mm compression (sets k with alpha)
  double felt_alpha = 2.6;            ///< Hunt-Crossley exponent
  double felt_lambda_s_m = 0.1;       ///< Hunt-Crossley damping c / k [s/m]
  double strike_position = 0.125;     ///< fraction of L
  double horizontal_fraction = 0.05;  ///< force split 95/5 -> direction tan(theta) = 0.05/0.95
  double v_min_mps = 0.5;             ///< hammer speed at MIDI velocity 0
  double v_max_mps = 6.0;             ///< hammer speed at MIDI velocity 127
  double catch_distance_m = 0.01;     ///< backcheck: a hammer this far below the string is caught

  [[nodiscard]] ContactLaw felt_law() const noexcept {
    return ContactLaw::from_reference(felt_force_1mm_n, 1e-3, felt_alpha, felt_lambda_s_m);
  }
  /// v = v_min (v_max / v_min)^(vel / 127), DESIGN.md "Dynamics".
  [[nodiscard]] double speed_for_velocity(double midi_velocity) const noexcept {
    return v_min_mps * std::pow(v_max_mps / v_min_mps, midi_velocity / 127.0);
  }
};

/// Lumped board at one bridge segment: one mode from mass, resistance and stiffness
/// (overdamped with the defaults: a resistive board, ADR-0001 9.7).
struct LumpedBoardSpec {
  double mass_kg = 0.02;
  double resistance_kg_s = 500.0;
  double stiffness_n_m = 2.0e5;
};

struct StringKeySpec {
  static constexpr int kMaxUnison = 3;
  int midi_note = 60;
  int unison = 1;
  StringPhysics strings[kMaxUnison];
  double detune_cents[kMaxUnison] = {0.0, 0.0, 0.0};
  HammerSpec hammer;
  LumpedBoardSpec board;
  double horizontal_admittance_factor = 0.1;  ///< horizontal polarization sees this x Y_segment
  /// Frequency offset of the horizontal polarization [cents]. With none, the combination of
  /// polarizations that does not move the bridge is an exact dark mode and the aftersound
  /// never reaches the board (Weinreich's mechanism needs a small mistuning).
  double polarization_detune_cents = 0.0;
  double pickup_position = 0.37;  ///< string pickup tap (fraction of L)
  double output_gain = 1.0;       ///< board velocity [m/s] -> output
  bool attach_to_board = true;    ///< false: bridge end fixed (uncoupled string)
  double fs = 48000.0;
};

/// Per-sample telemetry buffers (each nullable, length n).
struct KeyTelemetry {
  float* force = nullptr;            ///< total hammer force on the strings [N]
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

  static std::size_t required_bytes(const StringKeySpec& spec) noexcept {
    std::size_t b = ModalBank<T>::required_bytes(1, 1) * 2;
    for (int i = 0; i < spec.unison; ++i)
      for (int pol = 0; pol < 2; ++pol)
        b += CBString<T>::required_bytes(string_mode_count(polarized(spec, i, pol), spec.fs), kInterior);
    b += Cluster<T>::required_bytes(capacity(spec));
    return b + 4 * Arena::kAlign;
  }

  /// Build the key in the arena. Off the audio thread.
  Status init(Arena& arena, const StringKeySpec& spec) noexcept {
    if (spec.unison < 1 || spec.unison > kMaxUnison || !(spec.fs > 0.0)) return Status::invalid_argument;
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
    // Hammer: rigid body.
    if (Status s = hammer_.init(arena, 1, 1, fs); s != Status::ok) return s;
    ModeCoeffs hc;
    if (const Status s = design_rigid_body(spec.hammer.mass_kg, fs, hc); s != Status::ok) return s;
    hammer_.set_mode(0, hc);
    hammer_.set_weight(0, 0, 1.0);
    hammer_.prepare();
    // Strings: vertical and horizontal polarization per unison string.
    const double pos[kInterior] = {spec.hammer.strike_position, spec.pickup_position};
    for (int i = 0; i < spec.unison; ++i) {
      for (int pol = 0; pol < 2; ++pol) {
        const StringPhysics sp = polarized(spec, i, pol);
        CBString<T>& str = strings_[2 * i + pol];
        if (Status s = str.init(arena, string_mode_count(sp, fs), kInterior, fs); s != Status::ok) return s;
        if (Status s = configure_cb_string(str, sp, pos); s != Status::ok) return s;
      }
    }
    if (Status s = cluster_.init(arena, capacity(spec), fs); s != Status::ok) return s;
    ib_ = cluster_.add_bank(&board_);
    ih_ = cluster_.add_bank(&hammer_);
    const int host = spec.attach_to_board ? ib_ : -1;
    const double wh = std::sqrt(spec.horizontal_admittance_factor);
    const int ph = cluster_.bank_port(ih_, 0);
    const double h = spec.hammer.horizontal_fraction;
    const double theta = std::atan2(h, 1.0 - h);
    for (int i = 0; i < spec.unison; ++i) {
      const int sv = cluster_.add_string(&strings_[2 * i], host, 0, 1.0);
      const int sh = cluster_.add_string(&strings_[2 * i + 1], host, 0, wh);
      const Term row[3] = {{ph, 1.0},
                           {cluster_.string_port(sv, 0), -std::cos(theta)},
                           {cluster_.string_port(sh, 0), -std::sin(theta)}};
      contacts_[i] = cluster_.add_contact(row, spec.hammer.felt_law());
      if (contacts_[i] < 0) return Status::out_of_memory;
    }
    if (Status s = cluster_.prepare(); s != Status::ok) return s;
    for (int i = 0; i < spec.unison; ++i)
      cluster_.set_contact_compression(contacts_[i], -spec.hammer.catch_distance_m);
    ready_ = true;
    return Status::ok;
  }

  /// Throw the hammer at the strings with speed v [m/s]: it starts a gap of two samples
  /// of travel below them, so the first contact step has a zero force at its start.
  void strike(double speed_mps) noexcept {
    const double gap = 2.0 * speed_mps / spec_.fs;
    for (int i = 0; i < spec_.unison; ++i) cluster_.set_contact_compression(contacts_[i], -gap);
    hammer_.set_state(0, 0.0, speed_mps);
    caught_ = false;
  }
  void strike_velocity(double midi_velocity) noexcept {
    strike(spec_.hammer.speed_for_velocity(midi_velocity));
  }

  /// Render n samples into out (nullable) and the telemetry buffers (nullable).
  template <bool Audit = false>
  void process(float* out, int n, const KeyTelemetry* tel = nullptr) noexcept PM_NONBLOCKING {
    for (int k = 0; k < n; ++k) {
      double e0 = 0.0;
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
  [[nodiscard]] std::uint64_t newton_iterations() const noexcept { return cluster_.newton_iterations(); }
  [[nodiscard]] double max_balance_error() const noexcept { return max_balance_error_; }
  [[nodiscard]] int string_modes(int i) const noexcept { return strings_[2 * i].bank().modes(); }
  [[nodiscard]] const CBString<T>& string(int unison_index, int polarization) const noexcept {
    return strings_[2 * unison_index + polarization];
  }
  [[nodiscard]] const ModalBank<T>& hammer() const noexcept { return hammer_; }
  [[nodiscard]] const ModalBank<T>& board() const noexcept { return board_; }
  [[nodiscard]] const Cluster<T>& cluster() const noexcept { return cluster_; }
  [[nodiscard]] int contact_id(int unison_index) const noexcept { return contacts_[unison_index]; }

  /// The string physics of unison string i after detuning.
  static StringPhysics tuned(const StringKeySpec& spec, int i) noexcept {
    StringPhysics sp = spec.strings[i];
    sp.tension_n *= std::pow(2.0, 2.0 * spec.detune_cents[i] / 1200.0);  // f0 ~ sqrt(T)
    return sp;
  }
  /// ... and of its polarization (0 vertical, 1 horizontal, offset by polarization_detune_cents).
  static StringPhysics polarized(const StringKeySpec& spec, int i, int pol) noexcept {
    StringPhysics sp = tuned(spec, i);
    if (pol == 1) sp.tension_n *= std::pow(2.0, 2.0 * spec.polarization_detune_cents / 1200.0);
    return sp;
  }

 private:
  static Cluster<T>::Capacity capacity(const StringKeySpec& spec) noexcept {
    typename Cluster<T>::Capacity cap;
    cap.banks = 2;
    cap.strings = 2 * spec.unison;
    cap.ports = 1 + 2 * spec.unison;
    cap.junctions = 0;
    cap.contacts = spec.unison;
    cap.terms = 3 * spec.unison;
    cap.host_ports = 1;
    return cap;
  }

  // The backcheck: once every contact is open by more than catch_distance and the
  // hammer moves away, it is caught (its kinetic energy is reported as dissipated).
  void catch_hammer(double& dissipated) noexcept PM_NONBLOCKING {
    if (caught_) return;
    const double v = hammer_.velocity(0);
    if (v >= 0.0) return;
    for (int i = 0; i < spec_.unison; ++i)
      if (cluster_.contact_state(contacts_[i]).compression > -spec_.hammer.catch_distance_m) return;
    dissipated = 0.5 * spec_.hammer.mass_kg * v * v;
    hammer_.set_state(0, 0.0, 0.0);
    caught_ = true;
  }

  void write_telemetry(const KeyTelemetry& t, int k, double vb) const noexcept PM_NONBLOCKING {
    double force = 0.0;
    double comp = -1e9;
    double iters = 0.0;
    for (int i = 0; i < spec_.unison; ++i) {
      const ContactState& cs = cluster_.contact_state(contacts_[i]);
      force += cs.force;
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
      for (int s = 0; s < 2 * spec_.unison; ++s) fb -= (s % 2 == 0 ? 1.0 : wh) * cluster_.string_reaction(s);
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
};

}  // namespace pm
