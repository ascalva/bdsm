#pragma once
// BridgeKey: one piano key on one segment of a two-axis bridge (ADR-0002 sections 4 and 5), the
// test assembly of steps A1 and its wiring to the board stand-in (I5) and the FDN tail (I6).
// Unison strings, each polarization its own Craig-Bampton string on its own row (vertical on
// v_k, horizontal on h_k, weight 1); a hammer whose force splits by the signed tilt
// (hammer_row, in the board frame of board_frame.hpp); the board a TwoAxisBridge built from a
// BoardDescription: by default the board stand-in (standin_board.hpp), or any description
// (the synthetic draft board for the tests that need its geometry). The piano builder (A5)
// puts every key on one shared board; this key owns its board.
//
// High band. The board carries the high-band elements of ADR-0002 section 5 (default_high_band
// from the description's M, n, f_N and kappa_hb) on every segment, unless the spec turns them
// off. Their drive, high-passed at f_N once (HighBandDrive), runs one FDN tail with one line
// per element (high_band_tail.hpp); the cluster books the elements' whole T u^2 as dissipated
// and the audit books the network's input as outside work (one-way).
//
// Output. Two virtual mics (BridgeKeyOutput::mics, the default): each hears the board's own
// radiation (the description's far-field weights, TwoAxisBridge::radiate) plus the network's
// tap calibrated against that radiation (high_band_mic_gain), in pascals, times the mics' own
// gain mic_gain_per_pa (full scale per pascal: a placeholder that puts an ff C4 near -6 dBFS
// until step A5 calibrates the output level); it needs a board with mics (a board without any,
// such as the synthetic one, is refused: both channels would be silent). The radiation proxy
// of step A1 stays available (BridgeKeyOutput::volume_velocity): the board's volume velocity,
// or the segment's vertical velocity on a board without volume weights, times
// key.output_gain, on both channels; it runs radiate() only on calls that record the mics'
// radiation.

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>

#include "pm/assemblies/board_standin.hpp"
#include "pm/assemblies/bridge.hpp"
#include "pm/assemblies/fdn_drive.hpp"
#include "pm/assemblies/high_band_tail.hpp"
#include "pm/assemblies/piano_tables.hpp"
#include "pm/assemblies/standin_board.hpp"
#include "pm/assemblies/string_key.hpp"
#include "pm/config.hpp"
#include "pm/fp.hpp"
#include "pm/junctions/cluster.hpp"
#include "pm/resonators/cb_string.hpp"
#include "pm/resonators/fdn_tail.hpp"
#include "pm/resonators/modal_bank.hpp"
#include "pm/resonators/string_modes.hpp"
#include "pm/rt/arena.hpp"

namespace pm {

/// What a BridgeKey's output channels carry.
enum class BridgeKeyOutput : std::uint8_t {
  mics = 0,             ///< mic 0 and mic 1: board radiation plus the calibrated FDN
  volume_velocity = 1,  ///< step A1's radiation proxy on both channels
};

/// The FDN parameters a BridgeKey starts from: one line per element (32 lines), their lengths
/// spread over n fs / 32 (1 +- 0.5), or where 0.5 has no set, the smallest wider spread on the
/// 0.01 grid that has one (max_length_spread 0.9; FdnTail::length_spread reports it). The
/// primes near n fs / 32 are too few for +-0.3 at some totals (6326, the draft board at
/// 48 kHz, among them); +-0.5 finds a set for every total above 4119 samples (every total
/// 2000-20000, seeds 1-3): on the stand-in (n 0.1617 /Hz) from 25.5 kHz. Below, the spread
/// widens: 0.58 at 22.05 kHz, 0.55 at 24 kHz, at most 0.75, down to a total of 2704 (16.7 kHz);
/// the 32 primes from 17 to 163 sum to 2706, so fewer samples have no set (16 kHz: 2588), nor
/// do 2713 and 2719, and the key is refused there ("fdn").
[[nodiscard]] inline FdnTailParams bridge_key_fdn_defaults() noexcept {
  FdnTailParams p;
  p.lines = fdn::kMaxLines;
  p.length_spread = 0.5;
  p.max_length_spread = fdn::kMaxLengthSpread;
  return p;
}

/// The mics output's gain [1/Pa], full scale per pascal at the mics: a placeholder, set so that
/// an ff C4 (velocity 127, unison 3, the default stand-in and mics) peaks at about -6 dBFS (its
/// 1.386 Pa peak times 0.36 is 0.499 full scale). Step A5 calibrates the output level. The
/// volume-velocity proxy keeps StringKeySpec::output_gain (M2's calibration for a board
/// velocity in m/s); the mics' pressure through that 4.0 put an ff C4 at +14.9 dBFS.
inline constexpr double kBridgeKeyMicGainPerPa = 0.36;

struct BridgeKeySpec {
  /// Strings, unison, detunes, hammer (its signed horizontal_fraction), pickup position,
  /// output_gain (the volume-velocity proxy's), fs and max_participants (the key's cluster's
  /// participant bound). Its lumped board, horizontal_admittance_factor and attach_to_board are not
  /// used: the board is the TwoAxisBridge, and each polarization has weight 1.
  StringKeySpec key;
  /// The bridge segment k the strings land on; -1: the board's own segment for key.midi_note
  /// (BoardDescription::note_segment).
  int segment = -1;
  /// The board's high-band elements (ADR-0002 section 5): default_high_band with these rules
  /// on every segment (the description must then give M, n, f_N and kappa_hb), or none.
  bool high_band = true;
  HighBandRules high_band_rules;
  /// The FDN tail the elements drive (ADR-0002 5.7), with the elements on (none without them):
  /// needs the description's n, eta and f_N, from which its board fields are taken
  /// (network_params). fdn_params.lines must give every element a line (32 for 32 elements),
  /// and the network must take the rest (FdnTail::validate at the key's fs: a set of line
  /// lengths for n fs at the spreads fdn_params allows among them).
  bool fdn = true;
  FdnTailParams fdn_params = bridge_key_fdn_defaults();
  /// The level rule's calibration (high_band_mic_gain), with the network on: a level_scale in
  /// [0, 1e6] and a band of band_octaves > 0 that holds at least one of the board's modes
  /// (invalid_high_band_calibration).
  HighBandCalibration fdn_calibration;
  /// mics needs a board with mics (BoardDescription::mics >= 1); on a board without them use
  /// volume_velocity.
  BridgeKeyOutput output = BridgeKeyOutput::mics;
  /// The mics output's gain [1/Pa] (kBridgeKeyMicGainPerPa, a placeholder until step A5),
  /// |mic_gain_per_pa| <= StringKeySpec::kMaxOutputGain. key.output_gain scales the proxy only.
  double mic_gain_per_pa = kBridgeKeyMicGainPerPa;
};

/// Per-sample telemetry (each nullable, length n).
struct BridgeKeyTelemetry {
  float* vertical = nullptr;        ///< segment velocity v_k [m/s]
  float* horizontal = nullptr;      ///< segment velocity h_k [m/s]
  float* volume = nullptr;          ///< board volume velocity [m^3/s] (0 without volume weights)
  float* force = nullptr;           ///< total hammer force on the strings [N] (sub-stepped: the step mean)
  double* energy = nullptr;         ///< the cluster's stored energy after the step [J]
  double* balance_error = nullptr;  ///< per-step combined audit error, normalized (audit renders)
  /// The high-band elements' absorbed energy per step, ClusterAudit::high_band_dissipated [J]
  /// (audit renders only).
  double* high_band = nullptr;
  /// Collects the elements' high-passed drive (the FDN's input), one frame per sample.
  FdnDriveBuffer* drive = nullptr;
  /// Per mic j: the board's own radiation and the FDN's calibrated part [Pa], before
  /// mic_gain_per_pa (the mics output is mic_gain_per_pa times their sum). With the
  /// volume-velocity output, a call that records the radiation runs radiate(); one that does
  /// not skips it.
  float* radiation[2] = {nullptr, nullptr};
  float* fdn[2] = {nullptr, nullptr};
  double* fdn_energy = nullptr;  ///< the FDN's stored energy after the step [J]
};

/// default_piano_key with the two-axis defaults of ADR-0002 Q5: polarization_detune_cents 0.0
/// (the termination-asymmetry control), the signed horizontal_fraction +0.05. segment -1: the
/// board's own segment for the note.
inline BridgeKeySpec default_bridge_key(int midi_note, double fs, int segment = -1) noexcept {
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
  static constexpr int kMics = HighBandTail<T>::kMics;

  static constexpr int kMaxElements = 2 * ModalBank<T>::kMaxPorts;

  /// The segment spec's strings land on, on board d (spec.segment, or the board's own for the
  /// note when it is -1), or -1.
  static int segment_of(const BridgeKeySpec& spec, const BoardDescription& d) noexcept {
    return spec.segment >= 0 ? spec.segment : board_segment_of_note(d, spec.key.midi_note);
  }

  /// The network's parameters on board d: spec.fdn_params with d's n, eta and f_N.
  [[nodiscard]] static FdnTailParams network_params(const BridgeKeySpec& spec,
                                                    const BoardDescription& d) noexcept {
    FdnTailParams p = spec.fdn_params;
    p.board.modal_density_per_hz = d.modal_density_per_hz;
    p.board.loss_factor = d.loss_factor;
    p.board.modal_cutoff_hz = d.band_edge_hz;
    return p;
  }

  /// The first field init() refuses ("segment", "board", "high_band" when the elements are on
  /// and default_high_band refuses the description or the rules, "fdn" when the network is on
  /// and the description lacks n, eta or f_N, or the network refuses network_params at the
  /// key's fs (HighBandTail::validate: fewer lines than elements, no set of line lengths for
  /// n fs at the spreads fdn_params allows, any other parameter FdnTail::configure refuses),
  /// "fdn_calibration" when the network is on and invalid_high_band_calibration refuses
  /// fdn_calibration on the board (a level_scale out of [0, 1e6] or NaN, a band_octaves not
  /// finite and > 0, or a band without any of the board's modes), "output" when it is out of
  /// range or the mics on a board without mics, "mic_gain_per_pa" when its magnitude exceeds
  /// StringKeySpec::kMaxOutputGain or it is NaN, "damper" for a key with a damper (StringKey's
  /// alone takes one), or StringKey's names for the key's own fields), or nullptr: then init()
  /// builds the key in an arena of required_bytes.
  static const char* invalid_field(const BridgeKeySpec& spec, const BoardDescription& board) noexcept {
    if (const char* f = StringKey<T>::invalid_field(spec.key)) return f;
    if (spec.key.damper.has_damper) return "damper";  // StringKey's damper only (the piano's: A5)
    if (invalid_board_field(board, spec.key.fs) != nullptr) return "board";
    const int k = segment_of(spec, board);
    if (k < 0 || k >= board.segments) return "segment";
    int ne = 0;
    if (spec.high_band) {
      HighBandElement e[kMaxElements];
      ne = default_high_band(board, spec.key.fs, e, spec.high_band_rules);
      if (ne == 0) return "high_band";
    }
    if (spec.fdn && ne > 0) {
      if (!(board.loss_factor > 0.0) || !(board.modal_density_per_hz > 0.0) || !(board.band_edge_hz > 0.0))
        return "fdn";
      // The network's own refusals, as HighBandTail::init and FdnTail::configure make them
      // (no arena, no loss fit; the line-length search runs).
      if (HighBandTail<T>::validate(ne, spec.key.fs, network_params(spec, board)) != Status::ok) return "fdn";
      // A calibration the level rule can use: without one the network rang at gain 0 (or NaN).
      if (invalid_high_band_calibration(spec.fdn_calibration, board) != nullptr) return "fdn_calibration";
    }
    if (spec.output != BridgeKeyOutput::mics && spec.output != BridgeKeyOutput::volume_velocity)
      return "output";
    // The mics hear the board's far-field mics: with none, both channels would be silent.
    if (spec.output == BridgeKeyOutput::mics && board.mics < 1) return "output";
    if (!(std::fabs(spec.mic_gain_per_pa) <= StringKeySpec::kMaxOutputGain)) return "mic_gain_per_pa";
    return nullptr;
  }
  /// On the default board stand-in (or `standin`).
  static const char* invalid_field(const BridgeKeySpec& spec,
                                   const BoardStandinSpec& standin = default_board_standin()) noexcept {
    if (validate(standin) != Status::ok) return "board";
    const std::size_t bytes = StandinBoard::required_bytes(standin);
    if (bytes == 0) return "board";
    HeapArena arena(bytes);
    StandinBoard b;
    if (b.init(arena, standin) != Status::ok) return "board";
    return invalid_field(spec, b.description());
  }

  /// The high-band elements init() puts on the board (into out, at least kMaxElements): their
  /// count, 0 with the elements off.
  static int high_band_of(const BridgeKeySpec& spec, const BoardDescription& board,
                          std::span<HighBandElement> out) noexcept {
    return spec.high_band ? default_high_band(board, spec.key.fs, out, spec.high_band_rules) : 0;
  }

  /// Arena bytes init() needs on board d, or 0 when the spec is invalid.
  static std::size_t required_bytes(const BridgeKeySpec& spec, const BoardDescription& board) noexcept {
    if (invalid_field(spec, board) != nullptr) return 0;
    HighBandElement e[kMaxElements];
    const int ne = high_band_of(spec, board, e);
    std::size_t b = TwoAxisBridge<T>::required_bytes(board, ne) + ModalBank<T>::required_bytes(1, 1);
    for (int i = 0; i < spec.key.unison; ++i)
      for (int pol = 0; pol < 2; ++pol)
        b += CBString<T>::required_bytes(
            string_mode_count(StringKey<T>::polarized(spec.key, i, pol), spec.key.fs), kInterior);
    b += Cluster<T>::required_bytes(
        capacity(spec.key.unison, spec.key.substeps > 0, spec.key.max_participants));
    if (spec.key.substeps > 0) {
      int modes = 0;
      for (int i = 0; i < spec.key.unison; ++i)
        for (int pol = 0; pol < 2; ++pol)
          modes += string_mode_count(StringKey<T>::polarized(spec.key, i, pol), spec.key.fs);
      b += Cluster<T>::required_bytes(fast_capacity(spec.key.unison)) +
           SubstepGroup<T>::required_bytes(modes, spec.key.substeps);
    }
    if (spec.fdn && ne > 0) b += HighBandTail<T>::required_bytes(board.modal_density_per_hz, spec.key.fs);
    return b + 6 * Arena::kAlign;
  }
  /// On the board stand-in `standin` (default: default_board_standin()), which the key builds
  /// in the same arena.
  static std::size_t required_bytes(const BridgeKeySpec& spec,
                                    const BoardStandinSpec& standin = default_board_standin()) noexcept {
    const std::size_t board = StandinBoard::required_bytes(standin);
    if (board == 0) return 0;
    HeapArena arena(board);
    StandinBoard b;
    if (b.init(arena, standin) != Status::ok) return 0;
    const std::size_t rest = required_bytes(spec, b.description());
    return rest == 0 ? 0 : board + rest + Arena::kAlign;
  }

  BridgeKey() = default;
  /// Quiesces the executor bound to the key's cluster, if any (Cluster::quiesce), before any of the
  /// key goes: no worker is then inside a job function that reads it. Off the audio thread.
  ~BridgeKey() { cluster_.quiesce(); }

  /// Build the key on board d in the arena (off the audio thread). invalid_argument, touching
  /// nothing, for an invalid spec; out_of_memory for a small arena. With an executor bound to the
  /// key's cluster (BridgeKeySpec's key.max_participants is its bound), it quiesces it first: the
  /// key's parts are carved again before the cluster's init(), which then forgets the binding.
  Status init(Arena& arena, const BridgeKeySpec& spec, const BoardDescription& board) noexcept {
    if (invalid_field(spec, board) != nullptr) return Status::invalid_argument;
    cluster_.quiesce();  // cluster_job.hpp's "Who quiesces": before any part is carved again
    return build(arena, spec, board);
  }
  /// Build the key on the board stand-in `standin` (default: default_board_standin()),
  /// generated in the same arena: BridgeKey's default board.
  Status init(Arena& arena, const BridgeKeySpec& spec,
              const BoardStandinSpec& standin = default_board_standin()) noexcept {
    ready_ = false;
    if (validate(standin) != Status::ok) return Status::invalid_argument;
    cluster_.quiesce();  // cluster_job.hpp's "Who quiesces": the stand-in is carved first
    if (const Status s = standin_.init(arena, standin); s != Status::ok) return s;
    const BoardDescription d = standin_.description();
    if (invalid_field(spec, d) != nullptr) return Status::invalid_argument;
    return build(arena, spec, d);
  }

  /// Throw the hammer at speed v [m/s], as StringKey::strike. Audio thread.
  bool strike(double speed_mps) noexcept PM_NONBLOCKING {
    if (!ready_ || !(speed_mps > 0.0 && speed_mps <= HammerSpec::kMaxSpeedMps)) return false;
    const double gap = 2.0 * speed_mps / spec_.key.fs;
    double dmax = -std::numeric_limits<double>::infinity();
    Cluster<T>& cc = contact_cluster();
    for (int i = 0; i < spec_.key.unison; ++i)
      dmax = std::fmax(dmax, cc.contact_state(contacts_[i]).compression);
    for (int i = 0; i < spec_.key.unison; ++i) {
      const double d = cc.contact_state(contacts_[i]).compression;
      cc.set_contact_compression(contacts_[i], d - dmax - gap);
    }
    hammer_.set_state(0, 0.0, speed_mps);
    caught_ = false;
    return true;
  }
  bool strike_velocity(double midi_velocity) noexcept PM_NONBLOCKING {
    return strike(spec_.key.hammer.speed_for_velocity(midi_velocity));
  }

  /// Render n samples into the two output channels (each nullable) and the telemetry
  /// (nullable). With Audit, each step's combined energy balance (the cluster and the FDN,
  /// the network's input booked as outside work) is tracked, normalized as StringKey's.
  template <bool Audit = false>
  void process(float* out0, float* out1, int n,
               const BridgeKeyTelemetry* tel = nullptr) noexcept PM_NONBLOCKING {
    if (!ready_) {
      for (int k = 0; k < n; ++k) {
        if (out0 != nullptr) out0[k] = 0.0f;
        if (out1 != nullptr) out1[k] = 0.0f;
      }
      return;
    }
    const ModalBank<T>& b = board_.board();
    const int pv = board_.vertical_port(segment_);
    const int phz = board_.horizontal_port(segment_);
    const bool net = tail_.ready();
    const bool mics = spec_.output == BridgeKeyOutput::mics;
    // The mics' radiation (O(mics N) per sample) only where it is heard or recorded, and the
    // proxy (O(N)) likewise. radiate() carries the previous step's velocities: after samples
    // that skipped it, the carry is primed from the velocities before this call's first step,
    // the sum radiate() would have carried, so the first pressure recorded is exact.
    const bool want_radiation =
        mics || (tel != nullptr && (tel->radiation[0] != nullptr || tel->radiation[1] != nullptr));
    const bool want_volume = !mics || (tel != nullptr && tel->volume != nullptr);
    if (want_radiation && !radiating_) board_.prime_radiation();
    radiating_ = want_radiation;
    for (int k = 0; k < n; ++k) {
      [[maybe_unused]] double e0 = 0.0;
      if constexpr (Audit) e0 = cluster_.energy() + (net ? tail_.energy() : 0.0);
      cluster_.template step<Audit>();
      if (net) {
        if (tel != nullptr && tel->drive != nullptr) {
          TeeDriveSink<HighBandTail<T>, FdnDriveBuffer> tee{&tail_, tel->drive};
          board_.drive_fdn(tee);
        } else {
          board_.drive_fdn(tail_);
        }
        tail_.template step<Audit>();
      } else if (tel != nullptr && tel->drive != nullptr) {
        board_.drive_fdn(*tel->drive);
      }
      double caught = 0.0;
      catch_hammer(caught);
      double p[kMaxBoardMics] = {};
      if (want_radiation) board_.radiate(p);
      double y[kMics] = {};
      for (int j = 0; j < kMics; ++j) y[j] = net ? fdn_gain_[j] * tail_.out(j) : 0.0;
      const double vol = want_volume ? board_.volume_velocity() : 0.0;
      if (mics) {
        if (out0 != nullptr) out0[k] = static_cast<float>(spec_.mic_gain_per_pa * (p[0] + y[0]));
        if (out1 != nullptr) out1[k] = static_cast<float>(spec_.mic_gain_per_pa * (p[1] + y[1]));
      } else {
        const double v = has_volume() ? vol : b.flow_end(pv);
        if (out0 != nullptr) out0[k] = static_cast<float>(spec_.key.output_gain * v);
        if (out1 != nullptr) out1[k] = static_cast<float>(spec_.key.output_gain * v);
      }
      if constexpr (Audit) {
        const double e1 = cluster_.energy() + (net ? tail_.energy() : 0.0);
        const ClusterAudit& au = cluster_.last_audit();
        const FdnAudit fa = net ? tail_.last_audit() : FdnAudit{};
        const double outside = fa.input + fa.coupling;  // the network's input: outside work
        const double err = (e1 - e0) - (au.ext_work - au.dissipated - caught + outside - fa.dissipated);
        const double gross = au.gross_work + fa.gross;
        const double denom =
            std::fmax(std::fmax(std::fmax(e0, e1), std::fabs(au.ext_work) + au.dissipated + caught +
                                                       std::fabs(outside) + fa.dissipated),
                      std::fmax(std::fmax(gross, prev_gross_), 1e-30));
        prev_gross_ = gross;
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
          for (int i = 0; i < spec_.key.unison; ++i)
            f += spec_.key.substeps > 0 ? group_.mean_force(contacts_[i])
                                        : cluster_.contact_state(contacts_[i]).force;
          tel->force[k] = static_cast<float>(f);
        }
        if (tel->energy != nullptr) tel->energy[k] = cluster_.energy();
        for (int j = 0; j < kMics; ++j) {
          if (tel->radiation[j] != nullptr) tel->radiation[j][k] = static_cast<float>(p[j]);
          if (tel->fdn[j] != nullptr) tel->fdn[j][k] = static_cast<float>(y[j]);
        }
        if (tel->fdn_energy != nullptr) tel->fdn_energy[k] = net ? tail_.energy() : 0.0;
      }
    }
  }
  /// One channel: mic 0 (or the proxy), as process(out, nullptr, ...).
  template <bool Audit = false>
  void process(float* out, int n, const BridgeKeyTelemetry* tel = nullptr) noexcept PM_NONBLOCKING {
    process<Audit>(out, nullptr, n, tel);
  }

  // ---------------------------------------------------------------- queries
  [[nodiscard]] bool ready() const noexcept { return ready_; }
  [[nodiscard]] const BridgeKeySpec& spec() const noexcept { return spec_; }
  /// The segment the strings land on.
  [[nodiscard]] int segment() const noexcept { return segment_; }
  /// The cluster's stored energy (strings, hammer, board, elements) [J].
  [[nodiscard]] double energy() const noexcept { return cluster_.energy(); }
  /// The FDN's stored energy [J] (0 without it).
  [[nodiscard]] double fdn_energy() const noexcept { return tail_.ready() ? tail_.energy() : 0.0; }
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
  /// The cluster of the hammer and the contacts: cluster() at the host rate, the fast cluster of
  /// a sub-stepped key (spec().key.substeps > 0; its group is cluster().substep_group(0)), which
  /// is cluster()'s: its configuration calls, prepare() and host update service refuse, its known
  /// efforts act in every sub-step (Cluster::add_substep_group).
  [[nodiscard]] Cluster<T>& contact_cluster() noexcept { return spec_.key.substeps > 0 ? fast_ : cluster_; }
  [[nodiscard]] const Cluster<T>& contact_cluster() const noexcept {
    return spec_.key.substeps > 0 ? fast_ : cluster_;
  }
  /// contact_cluster()'s contact of unison string i (0 <= i < spec().key.unison).
  [[nodiscard]] int contact_id(int unison_index) const noexcept { return contacts_[unison_index]; }
  [[nodiscard]] ModalBank<T>& hammer() noexcept { return hammer_; }
  /// The FDN tail (ready() only with the network on).
  [[nodiscard]] HighBandTail<T>& tail() noexcept { return tail_; }
  [[nodiscard]] const HighBandTail<T>& tail() const noexcept { return tail_; }
  /// The FDN's calibrated gain at mic j [Pa per sqrt(W)] (0 without the network or the mic).
  [[nodiscard]] double fdn_gain(int mic) const noexcept { return fdn_gain_[mic]; }
  /// The board stand-in the key built (ready() only when init used one).
  [[nodiscard]] const StandinBoard& standin() const noexcept { return standin_; }
  /// Precondition: 0 <= unison_index < spec().key.unison, polarization 0 (vertical) or 1.
  [[nodiscard]] CBString<T>& string(int unison_index, int polarization) noexcept {
    return strings_[2 * unison_index + polarization];
  }
  /// Cluster string index of unison string i's polarization (strings are added in that order).
  [[nodiscard]] static int string_index(int unison_index, int polarization) noexcept {
    return 2 * unison_index + polarization;
  }

 private:
  friend struct ClusterTestAccess;

  [[nodiscard]] bool has_volume() const noexcept { return board_.volume_velocity_available(); }

  Status build(Arena& arena, const BridgeKeySpec& spec, const BoardDescription& board) noexcept {
    ready_ = false;
    caught_ = false;
    radiating_ = true;  // the board at rest: radiate()'s carry (0) is current
    max_balance_error_ = 0.0;
    prev_gross_ = 0.0;
    fdn_gain_[0] = fdn_gain_[1] = 0.0;
    for (int& c : contacts_) c = -1;
    spec_ = spec;
    segment_ = segment_of(spec, board);
    const StringKeySpec& ks = spec.key;
    const double fs = ks.fs;
    HighBandElement elements[kMaxElements];
    const int ne = high_band_of(spec, board, elements);
    if (Status s = board_.init(arena, board, fs,
                               std::span<const HighBandElement>(elements, static_cast<std::size_t>(ne)));
        s != Status::ok)
      return s;
    if (spec.fdn && ne > 0) {
      if (Status s = tail_.init(arena, ne, fs, network_params(spec, board)); s != Status::ok) return s;
      for (int j = 0; j < kMics; ++j)
        fdn_gain_[j] =
            high_band_mic_gain(board, j, tail_.network().modal_density_per_hz(), spec.fdn_calibration);
    }
    // A sub-stepped key's hammer, strings and contacts run at K fs (ADR-0002 6.2), as StringKey's.
    const int K = ks.substeps;
    const double fs_fast = K > 0 ? K * fs : fs;
    if (Status s = hammer_.init(arena, 1, 1, fs_fast); s != Status::ok) return s;
    ModeCoeffs hc;
    if (const Status s = design_rigid_body(ks.hammer.mass_kg, fs_fast, hc); s != Status::ok) return s;
    hammer_.set_mode(0, hc);
    hammer_.set_weight(0, 0, 1.0);
    hammer_.prepare();
    const double pos[kInterior] = {ks.hammer.strike_position, ks.pickup_position};
    int modes = 0;
    for (int i = 0; i < ks.unison; ++i)
      for (int pol = 0; pol < 2; ++pol) {
        const StringPhysics sp = StringKey<T>::polarized(ks, i, pol);
        CBString<T>& str = strings_[2 * i + pol];
        if (Status s = str.init(arena, string_mode_count(sp, fs), kInterior, fs_fast); s != Status::ok)
          return s;
        if (Status s = configure_cb_string(str, sp, pos); s != Status::ok) return s;
        if (ks.hammer.width_m > 0.0)
          if (Status s = set_span_port(str, sp, 0, ks.hammer.strike_position, ks.hammer.width_m);
              s != Status::ok)
            return s;
        modes += str.bank().modes();
      }
    if (Status s = cluster_.init(arena, capacity(ks.unison, K > 0, ks.max_participants), fs); s != Status::ok)
      return s;
    ib_ = cluster_.add_bank(&board_.board());
    Cluster<T>& cc = K > 0 ? fast_ : cluster_;
    if (K > 0) {
      if (Status s = fast_.init(arena, fast_capacity(ks.unison), fs_fast); s != Status::ok) return s;
      if (Status s = group_.init(arena, &fast_, K, modes); s != Status::ok) return s;
    }
    ih_ = cc.add_bank(&hammer_);
    const int ph = cc.bank_port(ih_, 0);
    const int gi = K > 0 ? cluster_.add_substep_group(&group_) : -1;
    for (int i = 0; i < ks.unison; ++i) {
      int sv = -1, sh = -1;
      if (K > 0) {  // unattached in the fast cluster, their boundaries on v_k and h_k at the host rate
        sv = fast_.add_string(&strings_[2 * i]);
        sh = fast_.add_string(&strings_[2 * i + 1]);
        if (sv < 0 || sh < 0 ||
            cluster_.add_substep_string(gi, sv, ib_, board_.vertical_port(segment_), 1.0) < 0 ||
            cluster_.add_substep_string(gi, sh, ib_, board_.horizontal_port(segment_), 1.0) < 0)
          return Status::out_of_memory;
      } else if (!board_.attach(cluster_, ib_, segment_, &strings_[2 * i], &strings_[2 * i + 1], sv, sh)) {
        return Status::out_of_memory;
      }
      Term row[3];
      TwoAxisBridge<T>::hammer_row(ph, cc.string_port(sv, 0), cc.string_port(sh, 0),
                                   ks.hammer.horizontal_fraction, row);
      contacts_[i] = cc.add_contact(row, ks.hammer.felt_law());
      if (contacts_[i] < 0) return Status::out_of_memory;
    }
    if (Status s = cluster_.prepare(); s != Status::ok) return s;  // prepares the fast cluster too
    for (int i = 0; i < ks.unison; ++i) cc.set_contact_compression(contacts_[i], -ks.hammer.catch_distance_m);
    ready_ = true;
    return Status::ok;
  }

  /// The key's cluster: the board's bank (two host rows), its strings, and the hammer and contacts
  /// at the host rate; `bound` its participant bound (StringKeySpec::max_participants).
  static Cluster<T>::Capacity capacity(int unison, bool substepped, int bound) noexcept {
    typename Cluster<T>::Capacity cap;
    cap.banks = substepped ? 1 : 2;  // a sub-stepped key's hammer and contacts are in its fast cluster
    cap.strings = 2 * unison;
    cap.ports = substepped ? 0 : 1 + 2 * unison;
    cap.junctions = 0;
    cap.contacts = substepped ? 0 : unison;
    cap.terms = substepped ? 0 : 3 * unison;
    cap.host_ports = 2;
    cap.substep_groups = substepped ? 1 : 0;
    cap.max_participants = bound;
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

  void catch_hammer(double& dissipated) noexcept PM_NONBLOCKING {
    if (caught_) return;
    const double v = hammer_.velocity(0);
    if (v >= 0.0) return;
    for (int i = 0; i < spec_.key.unison; ++i)
      if (contact_cluster().contact_state(contacts_[i]).compression > -spec_.key.hammer.catch_distance_m)
        return;
    dissipated = 0.5 * spec_.key.hammer.mass_kg * v * v;
    hammer_.set_state(0, 0.0, 0.0);
    caught_ = true;
  }

  BridgeKeySpec spec_;
  StandinBoard standin_;
  TwoAxisBridge<T> board_;
  HighBandTail<T> tail_;
  ModalBank<T> hammer_;
  CBString<T> strings_[2 * kMaxUnison];
  Cluster<T> cluster_;
  double fdn_gain_[kMics] = {};
  int contacts_[kMaxUnison] = {-1, -1, -1};
  int segment_ = 0;
  int ib_ = -1;
  int ih_ = -1;
  bool ready_ = false;
  bool caught_ = false;
  bool radiating_ = true;  ///< radiate() ran on the last step (its carry is current)
  double max_balance_error_ = 0.0;
  double prev_gross_ = 0.0;
  // A sub-stepped key's fast side (spec_.key.substeps > 0), last: the host-rate path's members stay together.
  Cluster<T> fast_;
  SubstepGroup<T> group_;
};

}  // namespace pm
