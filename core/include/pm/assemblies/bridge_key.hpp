#pragma once
// BridgeKey: one piano key on one segment of a two-axis bridge (ADR-0002 section 4), the test
// assembly of step A1. Unison strings, each polarization its own Craig-Bampton string on its
// own row (vertical on v_k, horizontal on h_k, weight 1); a hammer whose force splits by the
// signed tilt (hammer_tilt_rad); the board a TwoAxisBridge built from a BoardDescription. The
// piano builder (A5) puts every key on one shared board; this key owns its board.
//
// The output is the board's volume velocity (TwoAxisBridge::volume_velocity, a radiation
// proxy) times output_gain, or the segment's vertical velocity times output_gain on a board
// without volume weights.
//
// The board carries the high-band elements of ADR-0002 section 5 (default_high_band, from the
// description's M, n, f_N and kappa_hb), on every segment, unless the spec turns them off; the
// telemetry can collect their FDN drive.

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>

#include "pm/assemblies/bridge.hpp"
#include "pm/assemblies/fdn_drive.hpp"
#include "pm/assemblies/piano_tables.hpp"
#include "pm/assemblies/string_key.hpp"
#include "pm/config.hpp"
#include "pm/fp.hpp"
#include "pm/junctions/cluster.hpp"
#include "pm/resonators/cb_string.hpp"
#include "pm/resonators/modal_bank.hpp"
#include "pm/resonators/string_modes.hpp"
#include "pm/rt/arena.hpp"

namespace pm {

struct BridgeKeySpec {
  /// Strings, unison, detunes, hammer (its signed horizontal_fraction), pickup position,
  /// output_gain and fs. Its lumped board, horizontal_admittance_factor and attach_to_board
  /// are not used: the board is the TwoAxisBridge, and each polarization has weight 1.
  StringKeySpec key;
  int segment = 0;  ///< the bridge segment k the strings land on
  /// The board's high-band elements (ADR-0002 section 5): default_high_band with these rules
  /// on every segment (the description must then give M, n, f_N and kappa_hb), or none.
  bool high_band = true;
  HighBandRules high_band_rules;
};

/// Per-sample telemetry (each nullable, length n).
struct BridgeKeyTelemetry {
  float* vertical = nullptr;        ///< segment velocity v_k [m/s]
  float* horizontal = nullptr;      ///< segment velocity h_k [m/s]
  float* volume = nullptr;          ///< board volume velocity [m^3/s] (0 without volume weights)
  float* force = nullptr;           ///< total hammer force on the strings [N]
  double* energy = nullptr;         ///< stored energy after the step [J]
  double* balance_error = nullptr;  ///< per-step audit error, normalized (audit renders)
  /// The high-band elements' absorbed energy per step, ClusterAudit::high_band_dissipated [J]
  /// (audit renders only).
  double* high_band = nullptr;
  /// Collects the elements' FDN drive (TwoAxisBridge::drive_fdn), one frame per sample.
  FdnDriveBuffer* drive = nullptr;
};

/// default_piano_key with the two-axis defaults of ADR-0002 Q5: polarization_detune_cents 0.0
/// (the termination-asymmetry control), the signed horizontal_fraction +0.05.
inline BridgeKeySpec default_bridge_key(int midi_note, double fs, int segment) noexcept {
  BridgeKeySpec s;
  s.key = default_piano_key(midi_note, fs);
  s.key.polarization_detune_cents = 0.0;
  s.key.hammer.horizontal_fraction = 0.05;
  s.segment = segment;
  return s;
}

template <class T>
class BridgeKey {
 public:
  static constexpr int kMaxUnison = StringKeySpec::kMaxUnison;
  static constexpr int kInterior = 2;  // hammer port, pickup port

  static constexpr int kMaxElements = 2 * ModalBank<T>::kMaxPorts;

  /// The first field init() refuses ("segment", "board", "high_band" when the elements are on
  /// and default_high_band refuses the description or the rules, or StringKey's names for the
  /// key's own fields), or nullptr.
  static const char* invalid_field(const BridgeKeySpec& spec, const BoardDescription& board) noexcept {
    if (const char* f = StringKey<T>::invalid_field(spec.key)) return f;
    if (invalid_board_field(board, spec.key.fs) != nullptr) return "board";
    if (spec.segment < 0 || spec.segment >= board.segments) return "segment";
    if (spec.high_band) {
      HighBandElement e[kMaxElements];
      if (default_high_band(board, spec.key.fs, e, spec.high_band_rules) == 0) return "high_band";
    }
    return nullptr;
  }

  /// The high-band elements init() puts on the board (into out, at least kMaxElements): their
  /// count, 0 with the elements off.
  static int high_band_of(const BridgeKeySpec& spec, const BoardDescription& board,
                          std::span<HighBandElement> out) noexcept {
    return spec.high_band ? default_high_band(board, spec.key.fs, out, spec.high_band_rules) : 0;
  }

  /// Arena bytes init() needs, or 0 when the spec is invalid.
  static std::size_t required_bytes(const BridgeKeySpec& spec, const BoardDescription& board) noexcept {
    if (invalid_field(spec, board) != nullptr) return 0;
    HighBandElement e[kMaxElements];
    const int ne = high_band_of(spec, board, e);
    std::size_t b = TwoAxisBridge<T>::required_bytes(board, ne) + ModalBank<T>::required_bytes(1, 1);
    for (int i = 0; i < spec.key.unison; ++i)
      for (int pol = 0; pol < 2; ++pol)
        b += CBString<T>::required_bytes(
            string_mode_count(StringKey<T>::polarized(spec.key, i, pol), spec.key.fs), kInterior);
    b += Cluster<T>::required_bytes(capacity(spec.key.unison));
    return b + 4 * Arena::kAlign;
  }

  /// Build the key in the arena (off the audio thread). invalid_argument, touching nothing,
  /// for an invalid spec; out_of_memory for a small arena.
  Status init(Arena& arena, const BridgeKeySpec& spec, const BoardDescription& board) noexcept {
    if (invalid_field(spec, board) != nullptr) return Status::invalid_argument;
    ready_ = false;
    caught_ = false;
    max_balance_error_ = 0.0;
    prev_gross_ = 0.0;
    for (int& c : contacts_) c = -1;
    spec_ = spec;
    const StringKeySpec& ks = spec.key;
    const double fs = ks.fs;
    HighBandElement elements[kMaxElements];
    const int ne = high_band_of(spec, board, elements);
    if (Status s = board_.init(arena, board, fs,
                               std::span<const HighBandElement>(elements, static_cast<std::size_t>(ne)));
        s != Status::ok)
      return s;
    if (Status s = hammer_.init(arena, 1, 1, fs); s != Status::ok) return s;
    ModeCoeffs hc;
    if (const Status s = design_rigid_body(ks.hammer.mass_kg, fs, hc); s != Status::ok) return s;
    hammer_.set_mode(0, hc);
    hammer_.set_weight(0, 0, 1.0);
    hammer_.prepare();
    const double pos[kInterior] = {ks.hammer.strike_position, ks.pickup_position};
    for (int i = 0; i < ks.unison; ++i)
      for (int pol = 0; pol < 2; ++pol) {
        const StringPhysics sp = StringKey<T>::polarized(ks, i, pol);
        CBString<T>& str = strings_[2 * i + pol];
        if (Status s = str.init(arena, string_mode_count(sp, fs), kInterior, fs); s != Status::ok) return s;
        if (Status s = configure_cb_string(str, sp, pos); s != Status::ok) return s;
      }
    if (Status s = cluster_.init(arena, capacity(ks.unison), fs); s != Status::ok) return s;
    ib_ = cluster_.add_bank(&board_.board());
    ih_ = cluster_.add_bank(&hammer_);
    const int ph = cluster_.bank_port(ih_, 0);
    for (int i = 0; i < ks.unison; ++i) {
      int sv = -1, sh = -1;
      if (!board_.attach(cluster_, ib_, spec.segment, &strings_[2 * i], &strings_[2 * i + 1], sv, sh))
        return Status::out_of_memory;
      Term row[3];
      TwoAxisBridge<T>::hammer_row(ph, cluster_.string_port(sv, 0), cluster_.string_port(sh, 0),
                                   ks.hammer.horizontal_fraction, row);
      contacts_[i] = cluster_.add_contact(row, ks.hammer.felt_law());
      if (contacts_[i] < 0) return Status::out_of_memory;
    }
    if (Status s = cluster_.prepare(); s != Status::ok) return s;
    for (int i = 0; i < ks.unison; ++i)
      cluster_.set_contact_compression(contacts_[i], -ks.hammer.catch_distance_m);
    ready_ = true;
    return Status::ok;
  }

  /// Throw the hammer at speed v [m/s], as StringKey::strike. Audio thread.
  bool strike(double speed_mps) noexcept PM_NONBLOCKING {
    if (!ready_ || !(speed_mps > 0.0 && speed_mps <= HammerSpec::kMaxSpeedMps)) return false;
    const double gap = 2.0 * speed_mps / spec_.key.fs;
    double dmax = -std::numeric_limits<double>::infinity();
    for (int i = 0; i < spec_.key.unison; ++i)
      dmax = std::fmax(dmax, cluster_.contact_state(contacts_[i]).compression);
    for (int i = 0; i < spec_.key.unison; ++i) {
      const double d = cluster_.contact_state(contacts_[i]).compression;
      cluster_.set_contact_compression(contacts_[i], d - dmax - gap);
    }
    hammer_.set_state(0, 0.0, speed_mps);
    caught_ = false;
    return true;
  }
  bool strike_velocity(double midi_velocity) noexcept PM_NONBLOCKING {
    return strike(spec_.key.hammer.speed_for_velocity(midi_velocity));
  }

  /// Render n samples into out (nullable) and the telemetry (nullable). With Audit, each
  /// step's energy balance error (normalized as StringKey's) is tracked.
  template <bool Audit = false>
  void process(float* out, int n, const BridgeKeyTelemetry* tel = nullptr) noexcept PM_NONBLOCKING {
    if (!ready_) {
      if (out != nullptr)
        for (int k = 0; k < n; ++k) out[k] = 0.0f;
      return;
    }
    const ModalBank<T>& b = board_.board();
    const int pv = board_.vertical_port(spec_.segment);
    const int phz = board_.horizontal_port(spec_.segment);
    for (int k = 0; k < n; ++k) {
      [[maybe_unused]] double e0 = 0.0;
      if constexpr (Audit) e0 = cluster_.energy();
      cluster_.template step<Audit>();
      if (tel != nullptr && tel->drive != nullptr) board_.drive_fdn(*tel->drive);
      double caught = 0.0;
      catch_hammer(caught);
      const double vol = board_.volume_velocity();
      const double y = has_volume() ? vol : b.flow_end(pv);
      if (out != nullptr) out[k] = static_cast<float>(spec_.key.output_gain * y);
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
        if (tel != nullptr && tel->high_band != nullptr) tel->high_band[k] = au.high_band_dissipated;
      }
      if (tel != nullptr) {
        if (tel->vertical != nullptr) tel->vertical[k] = static_cast<float>(b.flow_end(pv));
        if (tel->horizontal != nullptr) tel->horizontal[k] = static_cast<float>(b.flow_end(phz));
        if (tel->volume != nullptr) tel->volume[k] = static_cast<float>(vol);
        if (tel->force != nullptr) {
          double f = 0.0;
          for (int i = 0; i < spec_.key.unison; ++i) f += cluster_.contact_state(contacts_[i]).force;
          tel->force[k] = static_cast<float>(f);
        }
        if (tel->energy != nullptr) tel->energy[k] = cluster_.energy();
      }
    }
  }

  // ---------------------------------------------------------------- queries
  [[nodiscard]] bool ready() const noexcept { return ready_; }
  [[nodiscard]] const BridgeKeySpec& spec() const noexcept { return spec_; }
  [[nodiscard]] double energy() const noexcept { return cluster_.energy(); }
  [[nodiscard]] double max_balance_error() const noexcept { return max_balance_error_; }
  /// Reset the audit's running maximum (for example after a parametric change booked apart).
  void reset_balance_error() noexcept {
    max_balance_error_ = 0.0;
    prev_gross_ = 0.0;
  }
  [[nodiscard]] std::uint64_t newton_failures() const noexcept { return cluster_.newton_failures(); }
  [[nodiscard]] TwoAxisBridge<T>& bridge() noexcept { return board_; }
  [[nodiscard]] const TwoAxisBridge<T>& bridge() const noexcept { return board_; }
  [[nodiscard]] Cluster<T>& cluster() noexcept { return cluster_; }
  [[nodiscard]] const Cluster<T>& cluster() const noexcept { return cluster_; }
  [[nodiscard]] ModalBank<T>& hammer() noexcept { return hammer_; }
  /// Precondition: 0 <= unison_index < spec().key.unison, polarization 0 (vertical) or 1.
  [[nodiscard]] CBString<T>& string(int unison_index, int polarization) noexcept {
    return strings_[2 * unison_index + polarization];
  }
  /// Cluster string index of unison string i's polarization (strings are added in that order).
  [[nodiscard]] static int string_index(int unison_index, int polarization) noexcept {
    return 2 * unison_index + polarization;
  }

 private:
  [[nodiscard]] bool has_volume() const noexcept { return board_.volume_velocity_available(); }

  static Cluster<T>::Capacity capacity(int unison) noexcept {
    typename Cluster<T>::Capacity cap;
    cap.banks = 2;
    cap.strings = 2 * unison;
    cap.ports = 1 + 2 * unison;
    cap.junctions = 0;
    cap.contacts = unison;
    cap.terms = 3 * unison;
    cap.host_ports = 2;
    return cap;
  }

  void catch_hammer(double& dissipated) noexcept PM_NONBLOCKING {
    if (caught_) return;
    const double v = hammer_.velocity(0);
    if (v >= 0.0) return;
    for (int i = 0; i < spec_.key.unison; ++i)
      if (cluster_.contact_state(contacts_[i]).compression > -spec_.key.hammer.catch_distance_m) return;
    dissipated = 0.5 * spec_.key.hammer.mass_kg * v * v;
    hammer_.set_state(0, 0.0, 0.0);
    caught_ = true;
  }

  BridgeKeySpec spec_;
  TwoAxisBridge<T> board_;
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
