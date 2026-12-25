#pragma once
// -- Assemblies / BridgeKey: one piano key on a two-axis bridge, its FDN tail and two mics ------------------
// OBJECT:    one piano key (its hammer, unison strings and felt contacts) on one segment of a two-axis
//            bridge of its own board, the board's high-band elements driving an FDN tail, heard by two
//            virtual mics (or the volume-velocity proxy); all in one cluster (a sub-stepped key's hammer
//            side in a fast cluster it holds), plus the tail; serially, or as its cluster's jobs on a
//            bound executor, the output path then a unit that trails the cluster.
// INVARIANT: process() through jobs gives the bits of the serial process() (both channels, the
//            telemetry, the drive frames, states, the catch, the radiation's carry, the combined
//            balance, the observed doubles) at every participant count; the observer changes nothing
//            (assembly_process.hpp); with Audit the per-sample combined balance (the cluster and the
//            FDN, the network's input booked as outside work) holds to the cluster's T3 bound
//            (max_balance_error).
// ENFORCED:  structural (the serial loop, the job's hooks and the trailing unit call one set of
//            functions: plan_call and ready_radiation, then per sample sample_energy, drive_tail,
//            catch_hammers, end_sample and its pieces); test: test_assembly_process.cpp's "BridgeKey: the
//            observer sees each output in double, the bits process() casts, and changes nothing", "the
//            assemblies through jobs give the serial process()'s bits, serial executors" and its threaded
//            twin, "an assembly whose host update fails inside a job keeps its per-sample work, as the
//            serial twin" and its threaded twin; test_wire.cpp's "the combined audit closes per step: the
//            cluster, its 32 elements and the 32-line FDN", "the key's output is independent of the block
//            size" and "the proxy skips radiate() unless the mics' radiation is recorded; the recording
//            stays exact"; test_multi_cluster.cpp's "a BridgeKey's radiation is exact across jobs and calls
//            that skip it".
// SEE:       ADR-0002 4 (the two-axis bridge), 5 (the high band and the FDN), 6 (sub-stepping);
//            ADR-0003 4.9 (the output path trailing the cluster); assembly_process.hpp (the observer and
//            the job path); cluster.hpp, cluster_job.hpp and job_plan.hpp (the cluster, its job and the
//            job's trailing output unit); bridge.hpp (TwoAxisBridge: the board, its drive and radiation);
//            high_band_tail.hpp (the tail).
//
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
// gain mic_gain_per_pa (full scale per pascal: a placeholder with which an ff C4 peaks at -7.3 dBFS;
// the whole piano has another, piano_spec.hpp); it needs a board with mics (a board without any,
// such as the synthetic one, is refused: both channels would be silent). The radiation proxy
// of step A1 stays available (BridgeKeyOutput::volume_velocity): the board's volume velocity,
// or the segment's vertical velocity on a board without volume weights, times
// key.output_gain, on both channels; it runs radiate() only on calls that record the mics'
// radiation.
//
// The trailing output unit (ADR-0003 4.9; the P3 plan, P3.4). Nothing after the cluster's step feeds
// back into it: the FDN takes the elements' drives, the mics sum every board mode's velocity (two serial
// chains per mic, O(mics N) per sample: 8.3 us at 48 kHz on the full board's 3,433 modes, of a 20.8 us
// period, ADR-0003 4.9). So a key whose participant bound is above 1 (StringKeySpec::max_participants)
// puts this work in its jobs' trailing unit (job_plan.hpp), which a participant runs behind the driver,
// in sample order. It must read each sample as the step left it while the driver steps on, so the driver
// captures what it reads at the sample's end, in a ring of one job's samples (at most kControlPeriod). Who
// does what, for one sample:
//
//   piece                                  serially (and at a bound of 1)   with the unit
//   the energy before the step (Audit)     sample_energy: the cluster's     the cluster's: the driver, at
//                                          plus the FDN's                   the sample's begin; the FDN's:
//                                                                           the unit, before its step
//   the FDN's drive and step               drive_tail, on the board's       the unit, on the captured
//                                          drives                           drives
//   the catch                              catch_hammers                    the driver
//   the volume velocity, the proxy         volume, proxy                    the driver, captured
//   the cluster's audit, its energy after  read after the catch             the driver, captured
//   the mics' radiation                    radiate, on the board            the unit, on the captured
//                                                                           mode velocities
//   the channels, their casts              channels, write_channels         the unit
//   the telemetry                          both sides                       the cluster's side: the
//                                                                           driver; the output side: the
//                                                                           unit
//   the balance (Audit)                    balance                          participant 0 after the job,
//                                                                           in sample order, from both
//                                                                           sides' records
//   the observer                           begin, stepped, end              begin, stepped: the driver;
//                                                                           end: after the balance
//
// While a job runs, then, the tail, the bridge's high-pass (HighBandDrive) and the mics' carry belong
// to the unit (the driver readies the carry before the job's first sample, whose capture the unit waits
// for), and the balance's running values to participant 0 after it; every other state is the driver's
// and its units'. The bits are the serial process()'s: the same functions on the same values
// (the captures are copies), each state's samples in order on one participant at a time. An unprepared
// cluster (a host update that failed) still ends its samples, so its outputs go on as serially.

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>

#include "bdsm/assemblies/assembly_process.hpp"
#include "bdsm/assemblies/board_standin.hpp"
#include "bdsm/assemblies/bridge.hpp"
#include "bdsm/assemblies/fdn_drive.hpp"
#include "bdsm/assemblies/high_band_tail.hpp"
#include "bdsm/assemblies/piano_tables.hpp"
#include "bdsm/assemblies/standin_board.hpp"
#include "bdsm/assemblies/string_key.hpp"
#include "bdsm/config.hpp"
#include "bdsm/fp.hpp"
#include "bdsm/junctions/cluster.hpp"
#include "bdsm/junctions/multi_cluster_job.hpp"
#include "bdsm/resonators/cb_string.hpp"
#include "bdsm/resonators/fdn_tail.hpp"
#include "bdsm/resonators/modal_bank.hpp"
#include "bdsm/resonators/string_modes.hpp"
#include "bdsm/rt/arena.hpp"

namespace bdsm {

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
/// 2000-20000, seeds 1-3): on the stand-in (n 0.0611 /Hz) from 67.4 kHz. Below, the spread
/// widens: 0.56 at 64 kHz, 0.73 at 48 kHz, at most 0.75, down to a total of 2704; the 32 primes
/// from 17 to 163 sum to 2706, so fewer samples have no set, nor do 2713 and 2719. Below 45.8 kHz
/// the stand-in has fewer than kMinNetworkSamples, and the network gets that many.
[[nodiscard]] inline FdnTailParams bridge_key_fdn_defaults() noexcept {
  FdnTailParams p;
  p.lines = fdn::kMaxLines;
  p.length_spread = 0.5;
  p.max_length_spread = fdn::kMaxLengthSpread;
  return p;
}

/// The fewest samples a network of 32 lines is built with: 32 distinct primes from 17 up need 2704, and a few
/// totals just above have no set either (bridge_key_fdn_defaults). The stand-in board (n 0.0611 /Hz) has 2934
/// samples at 48 kHz, and 2696 at 44.1 kHz, which this raises by 4%.
inline constexpr double kMinNetworkSamples = 2800.0;

/// The mics output's gain [1/Pa], full scale per pascal at the mics: a placeholder that leaves one
/// loud key some room. An ff C4 (velocity 127, unison 3, the default stand-in and mics) peaks at
/// -7.3 dBFS (its 1.96 Pa times 0.22 is 0.43 full scale). The whole piano's is lower, to leave room
/// for chords (kPianoMicGainPerPa). The volume-velocity proxy keeps StringKeySpec::output_gain (M2's
/// calibration for a board velocity in m/s): the mics' ff C4 would come out of it at +18 dBFS.
inline constexpr double kBridgeKeyMicGainPerPa = 0.22;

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
  /// on every segment (the description must then give M, n, f_N and kappa_hb), or none. The rules'
  /// own scales are 1; default_bridge_key sets the stand-in's (standin_high_band_rules). The elements are
  /// the simple board's, 64 at most, two for each of 32 places: a board that would need more has its own
  /// modes up there, and is refused with them ("high_band").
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
  /// The mics output's gain [1/Pa] (by default kBridgeKeyMicGainPerPa, a placeholder),
  /// |mic_gain_per_pa| <= StringKeySpec::kMaxOutputGain. key.output_gain scales the proxy only.
  double mic_gain_per_pa = kBridgeKeyMicGainPerPa;
  /// The board's passes split into units of the key's jobs (BoardRanges; 1 and 1: whole). Fixed at init().
  BoardRanges board_ranges;
};

/// Per-sample telemetry (each nullable, length n). No two of a call's buffers, these and its output
/// channels, may overlap: through jobs whose outputs trail the cluster, two participants fill them side by
/// side (the file comment's "The trailing output unit").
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
/// (the termination-asymmetry control), the signed horizontal_fraction +0.05; and the stand-in
/// board's resistance above its modes (standin_high_band_rules), as the piano has it. segment -1: the
/// board's own segment for the note.
inline BridgeKeySpec default_bridge_key(int midi_note, double fs, int segment = -1,
                                        PianoModel model = PianoModel::grand_211) noexcept {
  BridgeKeySpec s;
  s.key = default_piano_key(midi_note, fs, model);
  s.key.polarization_detune_cents = 0.0;
  s.key.hammer.horizontal_fraction = 0.05;
  s.high_band_rules = standin_high_band_rules();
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

  /// The modal density [1/Hz] of the network that stands for a board of density n at fs: n, or where
  /// p.lines = 32 lines cannot share so few samples (n fs below kMinNetworkSamples), the density of that
  /// many. A denser network decays as the board does (eta alone sets that) and is as loud for the energy it
  /// holds (high_band_mic_gain); it takes up a little more: on the stand-in under 0.1 dB at 44.1 kHz, up to
  /// 1.6 at 22.05 and 2.6 at 16.
  [[nodiscard]] static double network_density_per_hz(const FdnTailParams& p, double n, double fs) noexcept {
    return p.lines == fdn::kMaxLines ? std::fmax(n, kMinNetworkSamples / fs) : n;
  }
  /// The network's parameters on board d: spec.fdn_params with d's n (network_density_per_hz), eta and f_N.
  [[nodiscard]] static FdnTailParams network_params(const BridgeKeySpec& spec,
                                                    const BoardDescription& d) noexcept {
    FdnTailParams p = spec.fdn_params;
    p.board.modal_density_per_hz = network_density_per_hz(p, d.modal_density_per_hz, spec.key.fs);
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
  /// StringKeySpec::kMaxOutputGain or it is NaN, "board_ranges" when a count of them is out of range,
  /// "damper" for a key with a damper (StringKey's alone takes one), or StringKey's names for the key's
  /// own fields), or nullptr: then init() builds the key in an arena of required_bytes.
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
    if (!spec.board_ranges.valid()) return "board_ranges";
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
        b += CBString<T>::required_bytes(StringKey<T>::bank_modes(spec.key, i, pol), kInterior);
    b += Cluster<T>::required_bytes(capacity(spec, board));
    if (spec.key.substeps > 0) {
      int modes = 0;
      for (int i = 0; i < spec.key.unison; ++i)
        for (int pol = 0; pol < 2; ++pol) modes += StringKey<T>::bank_modes(spec.key, i, pol);
      b += Cluster<T>::required_bytes(fast_capacity(spec.key.unison)) +
           SubstepGroup<T>::required_bytes(modes, spec.key.substeps);
    }
    if (spec.fdn && ne > 0)
      b += HighBandTail<T>::required_bytes(network_params(spec, board).board.modal_density_per_hz,
                                           spec.key.fs);
    if (trails(spec)) b += capture_bytes(board.modes, ne);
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

  /// Build the key on board d in the arena (off the audio thread). invalid_argument for an invalid spec,
  /// touching nothing: a key built before stays as it was, its executor bound. Otherwise an executor bound
  /// to the key's cluster (BridgeKeySpec's key.max_participants is its bound) is unbound first
  /// (Cluster::unbind_executor, which quiesces it: the key's parts are carved again before the cluster's
  /// init()): bind again after it. out_of_memory for a small arena leaves the key not ready(), and unbound.
  Status init(Arena& arena, const BridgeKeySpec& spec, const BoardDescription& board) noexcept {
    if (invalid_field(spec, board) != nullptr) return Status::invalid_argument;
    cluster_.unbind_executor();  // cluster_job.hpp's "Who quiesces": before any part is carved again
    jobs_ = {};                  // the binding's cap and last refusal go with it
    const Status st = build(arena, spec, board);
    // The key stands on the caller's board: a stand-in the last init() made goes. The board may be that
    // stand-in's own description(), read by the build above; the caller's copy of it holds for another init()
    // (StandinBoard::drop).
    standin_.drop();
    return st;
  }
  /// Build the key on the board stand-in `standin` (default: default_board_standin()), generated in the
  /// same arena: BridgeKey's default board. invalid_argument, touching nothing, for a stand-in that cannot be
  /// generated (StandinBoard::required_bytes is 0); for a key spec refused on the board, once that is
  /// generated: the key is then not ready(), and unbound.
  Status init(Arena& arena, const BridgeKeySpec& spec,
              const BoardStandinSpec& standin = default_board_standin()) noexcept {
    if (StandinBoard::required_bytes(standin) == 0) return Status::invalid_argument;
    cluster_.unbind_executor();  // cluster_job.hpp's "Who quiesces": the stand-in is carved first
    jobs_ = {};                  // the binding's cap and last refusal go with it
    ready_ = false;
    if (const Status s = standin_.init(arena, standin); s != Status::ok) return s;
    const BoardDescription d = standin_.description();
    if (invalid_field(spec, d) != nullptr) return Status::invalid_argument;
    return build(arena, spec, d);
  }

  /// Throw the hammer at speed v [m/s], as StringKey::strike. Audio thread.
  bool strike(double speed_mps) noexcept BDSM_NONBLOCKING {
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
  bool strike_velocity(double midi_velocity) noexcept BDSM_NONBLOCKING {
    return strike(spec_.key.hammer.speed_for_velocity(midi_velocity));
  }

  /// Render n samples into the two output channels (each nullable) and the telemetry
  /// (nullable). With Audit, each step's combined energy balance (the cluster and the FDN,
  /// the network's input booked as outside work) is tracked, normalized as StringKey's.
  ///
  /// Per call: plan_call (the call's buffers and what it computes), and before the first step
  /// ready_radiation (the mics' carry primed after samples that skipped it).
  /// Per sample: the energy before the step (with Audit: sample_energy, the cluster's and the FDN's),
  /// the cluster's step, the FDN's drive and step (drive_tail), the catch (catch_hammers), then the
  /// mics, the outputs, the balance and the telemetry (end_sample). obs (nullable; the default
  /// NoSampleObserver sees nothing, at no cost) sees each sample (assembly_process.hpp):
  /// begin_sample(k, Audit) before its step, stepped(k, Audit) after its catch (an observer that has it),
  /// end_sample(k, Audit, y) after its telemetry (through jobs whose outputs trail the cluster, after the
  /// job: outputs_deferred()), y the sample's kObserved doubles (ObservedValue: the two channels before
  /// their cast, each mic's radiation and FDN part, the volume velocity). While such a job runs, the output
  /// side is another participant's: begin_sample and stepped must not read the key's tail(), fdn_energy() or
  /// the bridge's drive(), which end_sample finds as the job's last sample left them. (The balance is made
  /// after the job, each sample's just before its end_sample, which finds max_balance_error() as the serial
  /// loop's does.) A key that is not ready() calls no observer. Real-time safe; on the audio thread, or on
  /// the participant that steps the key whole in a job of several clusters (join_whole).
  ///
  /// Through jobs: with an executor bound to the key (bind_executor), the samples run as the cluster's
  /// jobs (run_jobs: each to the next control tick at most), the same per-sample work in the job's
  /// hooks (JobHooks: the FDN and the catch after the sample, the mics, outputs, balance and telemetry
  /// at its end) or, with a participant bound above 1, its output part in the job's trailing unit
  /// (TrailingHooks; the file comment), with the same bits; the caller opens the executor's block around
  /// the call. A job refused runs nothing, and the rest of the call runs serially (last_job_status()).
  template <bool Audit = false, class Observer = NoSampleObserver>
  void process(float* out0, float* out1, int n, const BridgeKeyTelemetry* tel = nullptr,
               Observer* obs = nullptr) noexcept BDSM_NONBLOCKING {
    if (!ready_) {
      for (int k = 0; k < n; ++k) {
        if (out0 != nullptr) out0[k] = 0.0f;
        if (out1 != nullptr) out1[k] = 0.0f;
      }
      return;
    }
    const Call call = plan_call(out0, out1, tel);
    int k = 0;
    if (executor_bound())
      k = trailing_ ? run_through<Audit>(trailing_hooks_, call, obs, n)
                    : run_through<Audit>(hooks_, call, obs, n);
    if (k < n) ready_radiation(call);  // the jobs' hooks do so themselves
    for (; k < n; ++k) {
      [[maybe_unused]] const double e0 = sample_energy<Audit>(call);
      observe_begin(obs, k, Audit);
      cluster_.template step<Audit>();
      drive_tail<Audit>(call, board_.board().element_drive_row());
      const double caught = catch_hammers();
      observe_stepped(obs, k, Audit);
      end_sample<Audit>(call, k, e0, caught, obs);
    }
  }
  /// One channel: mic 0 (or the proxy), as process(out, nullptr, ...).
  template <bool Audit = false, class Observer = NoSampleObserver>
  void process(float* out, int n, const BridgeKeyTelemetry* tel = nullptr,
               Observer* obs = nullptr) noexcept BDSM_NONBLOCKING {
    process<Audit>(out, nullptr, n, tel, obs);
  }

  /// What process() hands an observer per sample (end_sample's y): kObserved doubles, indexed by
  /// ObservedValue.
  enum ObservedValue : int {
    kOut0 = 0,        ///< channel 0 before its cast (mic 0's pressure times the gain, or the proxy)
    kOut1 = 1,        ///< channel 1 before its cast
    kRadiation0 = 2,  ///< the board's radiation at mic 0 [Pa] (0 on a call that computes none)
    kRadiation1 = 3,  ///< ... at mic 1
    kFdn0 = 4,        ///< the FDN's calibrated part at mic 0 [Pa] (0 without the network)
    kFdn1 = 5,        ///< ... at mic 1
    kVolume = 6,      ///< the board's volume velocity [m^3/s] (0 on a call that computes none)
    kObserved = 7,    ///< the count
  };

  // -- The job path: the key's process() through its cluster's jobs -----------------------------------------
  // Off the audio thread: bind_executor, unbind_executor. Between process() calls: set_job_participants.
  // assembly_process.hpp's "Through jobs" says what a job of the key runs.

  /// Bind `executor` to the key's cluster (Cluster::bind_executor) with the key's hooks: process() then
  /// runs its samples as the cluster's jobs on it, each job with the executor's max_participants() at
  /// most (set_job_participants). Refused, changing nothing: not_ready if the key is not ready();
  /// otherwise as Cluster::bind_executor refuses (an executor above the key spec's max_participants,
  /// SerialSync on more than one participant). A sub-stepped key's fast cluster is its cluster's, and
  /// steps inside its jobs. init() unbinds: bind again after it. The executor must outlive the binding
  /// (unbind_executor, init(), or the key's end). Off the audio thread (it quiesces the executor bound
  /// before).
  template <rt::WaitPolicy Wait>
  Status bind_executor(rt::Executor& executor) noexcept {
    if (!ready_) return Status::not_ready;
    return trailing_ ? bind_assembly<Wait>(cluster_, executor, &trailing_hooks_, jobs_)
                     : bind_assembly<Wait>(cluster_, executor, &hooks_, jobs_);
  }
  /// Forget the binding (Cluster::unbind_executor, after the executor's quiesce): process() steps
  /// serially again. Off the audio thread.
  void unbind_executor() noexcept { cluster_.unbind_executor(); }
  /// process() runs through jobs: an executor is bound to the key's cluster with the key's hooks.
  [[nodiscard]] bool executor_bound() const noexcept { return cluster_.executor_bound_with(job_hooks()); }
  /// process() through jobs, or a job the key has joined, calls its observer's end_sample for a job's samples
  /// after the whole job, not after each sample (assembly_process.hpp): the outputs trail the cluster (the
  /// file comment's "The trailing output unit"), which a key of participant bound above 1 has them do. False
  /// unbound and out of such a job.
  [[nodiscard]] bool outputs_deferred() const noexcept { return trailing_ && (executor_bound() || joined()); }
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

  /// The objects join and join_whole declare to a job (MultiClusterJob::Capacity::objects): the bridge and
  /// the FDN tail.
  static constexpr int kJobObjects = 2;
  /// List the key's cluster in `job` as stepped per sample, with the key's hooks (MultiClusterJob::
  /// add_cluster), its outputs in their trailing unit where the key's participant bound is above 1. Its
  /// index there, or -1: a key not ready(), and as add_cluster refuses. The job's samples go nowhere until
  /// the first open_job. The key must outlive its membership; init(), unbind_executor() and the key's end
  /// dissolve the job.
  int join(MultiClusterJob<T>& job) noexcept {
    if (!ready_) return -1;
    const void* const holds[kJobObjects] = {&board_, &tail_};
    const int index = trailing_ ? job.add_cluster(cluster_, &trailing_hooks_, holds)
                                : job.add_cluster(cluster_, &hooks_, holds);
    // The buffers of the last process() call through jobs may be gone; and the hooks' plan (whether the FDN
    // and the mics run) is this key's from the first job on.
    if (index >= 0) open_job(nullptr, nullptr);
    return index;
  }
  /// List it in `job` as stepped whole by `unit`, the caller's, whose run<Audit>(n) calls process<Audit> for
  /// the job's n samples (MultiClusterJob::add_whole). False: a key not ready(), and as add_whole refuses.
  template <WholeJobUnit Unit>
  bool join_whole(MultiClusterJob<T>& job, Unit* unit) noexcept {
    const void* const holds[kJobObjects] = {&board_, &tail_};
    return ready_ && job.add_whole(cluster_, unit, holds);
  }
  /// The key is stepped per sample in a job of several clusters (join()).
  [[nodiscard]] bool joined() const noexcept { return cluster_.joined_with(job_hooks()); }
  /// The buffers, telemetry and observer of the next job of the job the key has joined, as process()'s
  /// arguments of those names, index 0 the job's first sample: call it before each run_job whose samples go
  /// somewhere new. The observer sees the job's samples from the participant that drives the key, their ends
  /// as outputs_deferred() says. Audio thread; real-time safe.
  template <class Observer = NoSampleObserver>
  void open_job(float* out0, float* out1, const BridgeKeyTelemetry* tel = nullptr,
                Observer* obs = nullptr) noexcept BDSM_NONBLOCKING {
    const Call call = plan_call(out0, out1, tel);
    if (trailing_)
      open_hooks(trailing_hooks_, call, SampleObserverRef::of(obs));
    else
      open_hooks(hooks_, call, SampleObserverRef::of(obs));
  }

  // ---------------------------------------------------------------- queries
  // The parts these return (the clusters, the strings, the board, ...) are those of a key that is ready():
  // after an init() that failed they may still stand on what the last one carved.
  [[nodiscard]] bool ready() const noexcept { return ready_; }
  [[nodiscard]] const BridgeKeySpec& spec() const noexcept { return spec_; }
  /// The segment the strings land on.
  [[nodiscard]] int segment() const noexcept { return segment_; }
  /// The cluster's stored energy (strings, hammer, board, elements) [J] (0 when not ready()).
  [[nodiscard]] double energy() const noexcept { return ready_ ? cluster_.energy() : 0.0; }
  /// The FDN's stored energy [J] (0 without it, or when not ready()).
  [[nodiscard]] double fdn_energy() const noexcept { return ready_ && tail_.ready() ? tail_.energy() : 0.0; }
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

  /// Build the key on `board`, its executor unbound (init()): every part again, and what the last init()
  /// left behind forgotten first. Not ready() from here until the last part is made.
  Status build(Arena& arena, const BridgeKeySpec& spec, const BoardDescription& board) noexcept {
    ready_ = false;
    caught_ = false;
    radiating_ = true;  // the board at rest: radiate()'s carry (0) is current
    max_balance_error_ = 0.0;
    prev_gross_ = 0.0;
    fdn_gain_[0] = fdn_gain_[1] = 0.0;
    tail_.drop();  // the last init()'s network: a key without one must not step it (its store may be gone)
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
    if (Status s = cluster_.init(arena, capacity(spec, board), fs); s != Status::ok) return s;
    // The trailing output unit's captures, with a participant to run it (the file comment).
    trailing_ = trails(spec);
    captures_ = Captures{};
    if (trailing_)
      if (Status s = captures_.init(arena, board.modes, ne); s != Status::ok) return s;
    ib_ = cluster_.add_bank(&board_.board());
    if (ib_ < 0) return Status::out_of_memory;  // no string may hang on "no host" unseen; capacity() has room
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
    if (Status s = ask_board_ranges(cluster_, ib_, spec.board_ranges); s != Status::ok) return s;
    if (Status s = cluster_.prepare(); s != Status::ok) return s;  // prepares the fast cluster too
    for (int i = 0; i < ks.unison; ++i) cc.set_contact_compression(contacts_[i], -ks.hammer.catch_distance_m);
    ready_ = true;
    return Status::ok;
  }

  /// The key's cluster: the bank of its board (two host rows), its strings, and the hammer and contacts
  /// at the host rate; the key's participant bound, the board's ranges and the trailing output unit.
  static Cluster<T>::Capacity capacity(const BridgeKeySpec& spec, const BoardDescription& board) noexcept {
    const int unison = spec.key.unison;
    const bool substepped = spec.key.substeps > 0;
    typename Cluster<T>::Capacity cap;
    cap.banks = substepped ? 1 : 2;  // a sub-stepped key's hammer and contacts are in its fast cluster
    cap.strings = 2 * unison;
    cap.ports = substepped ? 0 : 1 + 2 * unison;
    cap.junctions = 0;
    cap.contacts = substepped ? 0 : unison;
    cap.terms = substepped ? 0 : 3 * unison;
    cap.host_ports = 2;
    cap.wide_ports = wide_ports(board);
    cap.substep_groups = substepped ? 1 : 0;
    cap.max_participants = spec.key.max_participants;
    add_range_room(cap, spec.board_ranges);
    cap.trailing_units = trails(spec) ? 1 : 0;  // the output path behind the cluster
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

  // -- The trailing output unit's captures (the file comment) -----------------------------------------------

  /// Whether a key of this spec has its jobs' outputs trail the cluster: with a participant bound above
  /// 1, some participant may run them behind the driver; at 1 none can, and each sample's outputs follow its
  /// step as in the serial loop.
  [[nodiscard]] static bool trails(const BridgeKeySpec& spec) noexcept {
    return spec.key.max_participants > 1;
  }
  /// What the driver keeps of a sample for the work behind it: the cluster's side. On sharing granules
  /// (128 bytes) of its own: the driver writes the next sample's while the unit reads this one's.
  struct alignas(rt::kSharingGranule) ClusterCapture {
    double vol = 0.0;      ///< the board's volume velocity [m^3/s] (volume())
    double v = 0.0;        ///< the proxy's board velocity (proxy())
    double e0 = 0.0;       ///< with Audit: the cluster's stored energy before the step [J]
    double e1 = 0.0;       ///< with Audit: and after the catch [J]
    double caught = 0.0;   ///< with Audit: the energy the catch booked [J]
    ClusterAudit audit{};  ///< with Audit: the step's audit
  };
  /// What the unit makes of a sample, for participant 0 after the job (the balance, the observer): the
  /// output side. On granules of its own, as ClusterCapture.
  struct alignas(rt::kSharingGranule) OutputCapture {
    double p[kMaxBoardMics] = {};  ///< each mic's radiation [Pa]
    double y[kMics] = {};          ///< each mic's FDN part [Pa]
    double ch[2] = {};             ///< the two channels in double
    double fdn0 = 0.0;             ///< with Audit: the FDN's stored energy before its step [J] (0: no FDN)
    double fdn1 = 0.0;             ///< with Audit: and after it [J]
    FdnAudit fdn{};                ///< with Audit: its step's audit (zeros without it)
  };
  /// The ring: one job's samples (a job never runs more than kControlPeriod), sample s of the job at
  /// entry s of each array. The driver writes a sample's cluster entry and its two rows before it ends the
  /// sample, the unit reads them after (the protocol's captured word orders the two), and participant 0
  /// reads the output entries once the unit is counted. Carved at init, with the trailing unit only.
  struct Captures {
    std::span<ClusterCapture> cluster;  ///< [kControlPeriod]
    std::span<OutputCapture> output;    ///< [kControlPeriod]
    std::span<double> drives;           ///< [kControlPeriod][drive_stride]: the elements' drives u
    std::span<T> velocities;            ///< [kControlPeriod][mode_stride]: the board's mode velocities
    std::size_t drive_stride = 0;       ///< a drive row's stride, in doubles (row_stride)
    std::size_t mode_stride = 0;        ///< a velocity row's stride, in values of type T (row_stride)
    std::size_t elements = 0;           ///< a drive row's values
    std::size_t modes = 0;              ///< a velocity row's values

    /// Carve the ring for a board of this many modes and high-band elements: capture_bytes of them.
    Status init(Arena& arena, int board_modes, int board_elements) noexcept {
      modes = static_cast<std::size_t>(board_modes);
      elements = static_cast<std::size_t>(board_elements);
      mode_stride = row_stride<T>(modes);
      drive_stride = row_stride<double>(elements);
      cluster = arena.alloc<ClusterCapture>(kControlPeriod);
      output = arena.alloc<OutputCapture>(kControlPeriod);
      drives = arena.alloc<double>(kControlPeriod * drive_stride);
      velocities = arena.alloc<T>(kControlPeriod * mode_stride);
      return arena.failed() ? Status::out_of_memory : Status::ok;
    }
    /// Sample s's drives, and its mode velocities.
    [[nodiscard]] std::span<double> drive_row(int s) const noexcept BDSM_NONBLOCKING {
      return {drives.data() + static_cast<std::size_t>(s) * drive_stride, elements};
    }
    [[nodiscard]] std::span<T> velocity_row(int s) const noexcept BDSM_NONBLOCKING {
      return {velocities.data() + static_cast<std::size_t>(s) * mode_stride, modes};
    }
  };
  /// The stride of a ring's rows of n values of type U: whole sharing granules past the row's end wherever
  /// the arena's 64-byte-aligned block starts in one, so that no two rows share a granule (the driver
  /// fills one while the unit reads another).
  template <class U>
  [[nodiscard]] static constexpr std::size_t row_stride(std::size_t n) noexcept {
    const std::size_t bytes = n * sizeof(U) + Arena::kAlign;
    return (bytes + rt::kSharingGranule - 1) / rt::kSharingGranule * (rt::kSharingGranule / sizeof(U));
  }
  /// Captures::init's arena bytes.
  [[nodiscard]] static std::size_t capture_bytes(int modes, int elements) noexcept {
    return Arena::bytes_for<ClusterCapture>(kControlPeriod) +
           Arena::bytes_for<OutputCapture>(kControlPeriod) +
           Arena::bytes_for<double>(kControlPeriod * row_stride<double>(static_cast<std::size_t>(elements))) +
           Arena::bytes_for<T>(kControlPeriod * row_stride<T>(static_cast<std::size_t>(modes)));
  }

  // -- The per-sample work around the cluster's step --------------------------------------------------------
  // process() runs, per call, plan_call and ready_radiation; per sample: sample_energy (with Audit), the
  // cluster's step, drive_tail, catch_hammers, then end_sample (the mics, the outputs, the balance and the
  // telemetry). Each is a function so that every caller runs the same statements in the same order. They run
  // where the key is stepped (the audio thread; in a job of several clusters, the participant that claimed
  // it) and, where the outputs trail, the unit's part of them on the participant that runs the unit;
  // real-time safe, allocating nothing.

  /// One process() call's buffers and what it computes for every one of its samples (plan_call).
  struct Call {
    float* out0 = nullptr;                    ///< channel 0, or null
    float* out1 = nullptr;                    ///< channel 1, or null
    const BridgeKeyTelemetry* tel = nullptr;  ///< the telemetry, or null
    int pv = 0;                               ///< the segment's vertical port on the board
    int phz = 0;                              ///< its horizontal port
    bool net = false;                         ///< the FDN tail runs (tail_.ready())
    bool mics = false;                        ///< the output is the mics' (not the proxy)
    bool want_radiation = false;              ///< radiate() runs: the mics heard or recorded
    bool want_volume = false;                 ///< the volume velocity is computed: the proxy, or recorded
  };

  /// The call's plan: its buffers, the ports, and what it computes per sample. The mics' radiation
  /// (O(mics N) per sample) runs only where it is heard or recorded, and the proxy (O(N)) likewise.
  Call plan_call(float* out0, float* out1, const BridgeKeyTelemetry* tel) const noexcept BDSM_NONBLOCKING {
    Call c;
    c.out0 = out0;
    c.out1 = out1;
    c.tel = tel;
    c.pv = board_.vertical_port(segment_);
    c.phz = board_.horizontal_port(segment_);
    c.net = tail_.ready();
    c.mics = spec_.output == BridgeKeyOutput::mics;
    c.want_radiation =
        c.mics || (tel != nullptr && (tel->radiation[0] != nullptr || tel->radiation[1] != nullptr));
    c.want_volume = !c.mics || (tel != nullptr && tel->volume != nullptr);
    return c;
  }
  /// The mics' carry, for samples with plan c, on the thread that is about to step the first of them.
  /// radiate() carries the previous step's velocities: after samples that skipped it, the carry is primed
  /// from the velocities now, before that step, the sum radiate() would have carried, so the first pressure
  /// recorded is exact (radiating_ remembers whether the last sample ran it). A job's hooks call it at the
  /// job's first sample, not where the job is planned (open_job): the key may have stepped in between.
  void ready_radiation(const Call& c) noexcept BDSM_NONBLOCKING {
    if (c.want_radiation && !radiating_) board_.prime_radiation();
    radiating_ = c.want_radiation;
  }

  /// The stored energy before the sample's step [J], which the audited balance needs: the cluster's
  /// energy() plus, with the network, the FDN's, with Audit; 0 without (not read).
  template <bool Audit>
  [[nodiscard]] double sample_energy(const Call& c) const noexcept BDSM_NONBLOCKING {
    if constexpr (Audit) {
      return cluster_.energy() + (c.net ? tail_.energy() : 0.0);
    } else {
      return 0.0;
    }
  }

  /// The FDN after the cluster's step: the high-band elements' drives u of the step (the board's
  /// element_drive_row()), high-passed (TwoAxisBridge::drive_fdn) into the tail, and the tail's step
  /// (with Audit, its audit); the drive copied into the telemetry's drive buffer where it has one (also
  /// without the network).
  template <bool Audit>
  void drive_tail(const Call& c, std::span<const double> u) noexcept BDSM_NONBLOCKING {
    if (c.net) {
      if (c.tel != nullptr && c.tel->drive != nullptr) {
        TeeDriveSink<HighBandTail<T>, FdnDriveBuffer> tee{&tail_, c.tel->drive};
        board_.drive_fdn(u, tee);
      } else {
        board_.drive_fdn(u, tail_);
      }
      tail_.template step<Audit>();
    } else if (c.tel != nullptr && c.tel->drive != nullptr) {
      board_.drive_fdn(u, *c.tel->drive);
    }
  }

  /// The catch after the step (catch_hammer): the kinetic energy of the hammer if it is caught this
  /// sample [J], else 0, which the balance books as dissipated.
  [[nodiscard]] double catch_hammers() noexcept BDSM_NONBLOCKING {
    double caught = 0.0;
    catch_hammer(caught);
    return caught;
  }

  /// The sample's work after its step, its FDN and its catch, in process()'s order: the mics (the
  /// board's radiation p where the call wants it, each mic's FDN part y), the volume velocity where
  /// wanted, the two channels (channels()) cast into the call's outputs; with Audit the combined
  /// balance (balance()) and its telemetry; the telemetry's sample k; then the observer's end_sample
  /// with the sample's kObserved doubles (ObservedValue).
  template <bool Audit, class Observer>
  void end_sample(const Call& c, int k, [[maybe_unused]] double e0, [[maybe_unused]] double caught,
                  Observer* obs) noexcept BDSM_NONBLOCKING {
    double p[kMaxBoardMics] = {};
    if (c.want_radiation) board_.radiate(p);
    double y[kMics];
    fdn_parts(c, y);
    const double vol = volume(c);
    double ch[2];
    channels(c, p, y, proxy(c, vol), ch);
    write_channels(c, k, ch);
    if constexpr (Audit) {
      const double e1 = cluster_.energy() + (c.net ? tail_.energy() : 0.0);
      balance(c, k, e0, e1, caught, cluster_.last_audit(), c.net ? tail_.last_audit() : FdnAudit{});
    }
    if (c.tel != nullptr) {
      write_cluster_telemetry(c, k, vol);
      write_output_telemetry(c, k, p, y);
    }
    if (observing(obs)) {
      const double seen[kObserved] = {ch[0], ch[1], p[0], p[1], y[0], y[1], vol};
      obs->end_sample(k, Audit, std::span<const double>(seen, kObserved));
    }
  }

  // end_sample's pieces, each on the values it is given or on the one part it names (the cluster's side:
  // the board and the contacts as the step left them; the output side: the FDN tail).

  /// The board's volume velocity [m^3/s] of the step just taken where the call wants it, else 0.
  [[nodiscard]] double volume(const Call& c) const noexcept BDSM_NONBLOCKING {
    return c.want_volume ? board_.volume_velocity() : 0.0;
  }
  /// The proxy's board velocity, from the volume velocity `vol`: it, or on a board without volume weights
  /// the segment's vertical velocity [m/s]; 0 where the output is the mics' (not read).
  [[nodiscard]] double proxy(const Call& c, double vol) const noexcept BDSM_NONBLOCKING {
    if (c.mics) return 0.0;
    return has_volume() ? vol : board_.board().flow_end(c.pv);
  }
  /// Each mic's FDN part [Pa] into y (kMics of them): its calibrated gain times the tail's last tap, 0
  /// without the network.
  void fdn_parts(const Call& c, double* y) const noexcept BDSM_NONBLOCKING {
    for (int j = 0; j < kMics; ++j) y[j] = c.net ? fdn_gain_[j] * tail_.out(j) : 0.0;
  }
  /// The two channels in double into ch: mic_gain_per_pa times each mic's radiation p plus FDN part y,
  /// or on both the proxy, key.output_gain times v (proxy()).
  void channels(const Call& c, const double* p, const double* y, double v,
                double* ch) const noexcept BDSM_NONBLOCKING {
    if (c.mics) {
      ch[0] = spec_.mic_gain_per_pa * (p[0] + y[0]);
      ch[1] = spec_.mic_gain_per_pa * (p[1] + y[1]);
    } else {
      ch[0] = spec_.key.output_gain * v;
      ch[1] = ch[0];
    }
  }
  /// The channels cast into the call's outputs' sample k.
  static void write_channels(const Call& c, int k, const double* ch) noexcept BDSM_NONBLOCKING {
    if (c.out0 != nullptr) c.out0[k] = static_cast<float>(ch[0]);
    if (c.out1 != nullptr) c.out1[k] = static_cast<float>(ch[1]);
  }

  /// The audited balance of one sample (process<true>), the cluster's and the FDN's combined: the
  /// error of E+ - E = ext_work - dissipated - caught + outside - FDN dissipated, the network's input
  /// (its input and coupling work) booked as outside work, relative to the step's scale max(E, E+,
  /// |ext_work| + dissipated + caught + |outside| + FDN dissipated, this and the last sample's gross
  /// work (the cluster's plus the FDN's), 1e-30), into max_balance_error_ and the telemetry's
  /// balance_error[k]; the high-band elements' absorbed energy into its high_band[k]; the gross work
  /// carried to the next sample (prev_gross_), so the samples' order is the calls'. e0 and e1 are the
  /// stored energy, the cluster's plus the FDN's, before the step (sample_energy) and after the catch;
  /// caught is catch_hammers()'s, au the cluster's audit of the step, fa the FDN's (zeros without it).
  void balance(const Call& c, int k, double e0, double e1, double caught, const ClusterAudit& au,
               const FdnAudit& fa) noexcept BDSM_NONBLOCKING {
    const BridgeKeyTelemetry* tel = c.tel;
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

  /// The telemetry's sample k of the cluster's side (c.tel not null): the segment's velocities, the volume
  /// velocity `vol`, the hammer's force on the strings (summed in unison order; a sub-stepped key's step
  /// mean), the cluster's energy.
  void write_cluster_telemetry(const Call& c, int k, double vol) const noexcept BDSM_NONBLOCKING {
    const BridgeKeyTelemetry* tel = c.tel;
    const ModalBank<T>& b = board_.board();
    if (tel->vertical != nullptr) tel->vertical[k] = static_cast<float>(b.flow_end(c.pv));
    if (tel->horizontal != nullptr) tel->horizontal[k] = static_cast<float>(b.flow_end(c.phz));
    if (tel->volume != nullptr) tel->volume[k] = static_cast<float>(vol);
    if (tel->force != nullptr) {
      double f = 0.0;
      for (int i = 0; i < spec_.key.unison; ++i)
        f += spec_.key.substeps > 0 ? group_.mean_force(contacts_[i])
                                    : cluster_.contact_state(contacts_[i]).force;
      tel->force[k] = static_cast<float>(f);
    }
    if (tel->energy != nullptr) tel->energy[k] = cluster_.energy();
  }
  /// The telemetry's sample k of the output side (c.tel not null): each mic's radiation p and FDN part y,
  /// the FDN's energy after its step.
  void write_output_telemetry(const Call& c, int k, const double* p,
                              const double* y) const noexcept BDSM_NONBLOCKING {
    const BridgeKeyTelemetry* tel = c.tel;
    for (int j = 0; j < kMics; ++j) {
      if (tel->radiation[j] != nullptr) tel->radiation[j][k] = static_cast<float>(p[j]);
      if (tel->fdn[j] != nullptr) tel->fdn[j][k] = static_cast<float>(y[j]);
    }
    if (tel->fdn_energy != nullptr) tel->fdn_energy[k] = c.net ? tail_.energy() : 0.0;
  }

  // The trailing output unit's work (the file comment's table): the driver's capture at a sample's end,
  // the unit's sample, and participant 0's fold after the job. s is the job's sample, k the call's.

  /// The driver's part of sample k, after its step and catch: what the outputs and the balance read of
  /// the cluster, into the ring's entry s (the drives where drive_tail takes them, the mode velocities
  /// where the call wants the radiation; with Audit the energy, the caught energy and the audit), and the
  /// telemetry's cluster side.
  template <bool Audit>
  void capture_sample(const Call& c, int k, int s, [[maybe_unused]] double caught) noexcept BDSM_NONBLOCKING {
    ClusterCapture& cap = captures_.cluster[static_cast<std::size_t>(s)];
    cap.vol = volume(c);
    cap.v = proxy(c, cap.vol);
    if constexpr (Audit) {
      cap.e1 = cluster_.energy();
      cap.caught = caught;
      cap.audit = cluster_.last_audit();
    }
    if (c.net || (c.tel != nullptr && c.tel->drive != nullptr)) {
      const std::span<const double> u = board_.board().element_drive_row();
      const std::span<double> row = captures_.drive_row(s);
      for (std::size_t i = 0; i < row.size(); ++i) row[i] = u[i];
    }
    if (c.want_radiation) board_.copy_velocities(captures_.velocity_row(s));
    if (c.tel != nullptr) write_cluster_telemetry(c, k, cap.vol);
  }
  /// The trailing unit's sample k: the FDN's drive and step and the mics on the ring's entry s, the
  /// channels into the call's outputs, the telemetry's output side, and for participant 0 the values the
  /// observer sees and, with Audit, the FDN's energies and audit. Any participant, the job's samples in
  /// order; it reads and writes nothing of the cluster.
  template <bool Audit>
  void trail_sample(const Call& c, int k, int s) noexcept BDSM_NONBLOCKING {
    const ClusterCapture& cap = captures_.cluster[static_cast<std::size_t>(s)];
    OutputCapture& o = captures_.output[static_cast<std::size_t>(s)];
    if constexpr (Audit) o.fdn0 = c.net ? tail_.energy() : 0.0;
    drive_tail<Audit>(c, captures_.drive_row(s));
    for (double& x : o.p) x = 0.0;
    if (c.want_radiation) board_.radiate(std::span<const T>(captures_.velocity_row(s)), o.p);
    fdn_parts(c, o.y);
    channels(c, o.p, o.y, cap.v, o.ch);
    write_channels(c, k, o.ch);
    if constexpr (Audit) {
      o.fdn1 = c.net ? tail_.energy() : 0.0;
      o.fdn = c.net ? tail_.last_audit() : FdnAudit{};
    }
    if (c.tel != nullptr) write_output_telemetry(c, k, o.p, o.y);
  }
  /// Participant 0's part after the job's samples and their trail: each sample's combined balance (with
  /// Audit) from both sides' records, by the serial loop's sums (sample_energy's, end_sample's), then the
  /// observer's end, in sample order. base: the call's index of the job's first sample.
  template <bool Audit>
  void close_job(const Call& c, int base, int samples,
                 const SampleObserverRef& obs) noexcept BDSM_NONBLOCKING {
    for (int s = 0; s < samples; ++s) {
      const ClusterCapture& cap = captures_.cluster[static_cast<std::size_t>(s)];
      const OutputCapture& o = captures_.output[static_cast<std::size_t>(s)];
      if constexpr (Audit)
        balance(c, base + s, cap.e0 + o.fdn0, cap.e1 + o.fdn1, cap.caught, cap.audit, o.fdn);
      if (observing(&obs)) {
        const double seen[kObserved] = {o.ch[0], o.ch[1], o.p[0], o.p[1], o.y[0], o.y[1], cap.vol};
        obs.end_sample(base + s, Audit, std::span<const double>(seen, kObserved));
      }
    }
  }

  /// The hooks the key's jobs call: the trailing ones at a participant bound above 1, else the plain ones.
  [[nodiscard]] const void* job_hooks() const noexcept {
    return trailing_ ? static_cast<const void*>(&trailing_hooks_) : static_cast<const void*>(&hooks_);
  }
  /// The call's plan and observer handed to the hooks, for jobs whose first sample is the call's.
  template <class Hooks>
  static void open_hooks(Hooks& hooks, const Call& call,
                         const SampleObserverRef& obs) noexcept BDSM_NONBLOCKING {
    hooks.call = call;
    hooks.obs = obs;
    hooks.base = 0;
  }
  /// The first samples of a process() call of n samples as jobs with these hooks (run_jobs, which moves
  /// their base from job to job). The samples that ran.
  template <bool Audit, class Hooks, class Observer>
  int run_through(Hooks& hooks, const Call& call, Observer* obs, int n) noexcept BDSM_NONBLOCKING {
    open_hooks(hooks, call, SampleObserverRef::of(obs));
    return run_jobs<Audit>(cluster_, hooks, n, jobs_);
  }

  /// The key's hooks in its cluster's job (Cluster::bind_executor's Hooks; cluster_job.hpp calls them
  /// on the driver around each sample) at a participant bound of 1: the serial loop's per-sample
  /// work, around the job's sample instead of step(). process() sets the call's plan (plan_call: its
  /// buffers, telemetry and what it computes), its observer and (run_jobs) the job's first sample's index
  /// in the call, or open_job a job's of several clusters; the energy before the step and the caught energy
  /// pass from one hook to the next as the loop's locals do.
  struct JobHooks {
    BridgeKey* key = nullptr;  ///< the key (set where the key is made)
    Call call{};               ///< the process() call's plan (plan_call)
    int base = 0;              ///< the call's index of the running job's first sample
    SampleObserverRef obs{};   ///< the call's observer, or none
    double e0 = 0.0;           ///< the sample's energy before its step, the FDN's too (with Audit)
    double caught = 0.0;       ///< the energy the sample's catch booked

    /// Before the sample (before its host update and clock): the mics' carry, at the job's first; the
    /// audit's energy; the observer's begin.
    template <bool Audit>
    void at_sample_begin(int sample) noexcept BDSM_NONBLOCKING {
      if (sample == 0) key->ready_radiation(call);
      e0 = key->template sample_energy<Audit>(call);
      observe_begin(&obs, base + sample, Audit);
    }
    /// After the sample's commit and tick: the FDN's drive and step, then the catch.
    template <bool Audit>
    void after_tail(int /*sample*/) noexcept BDSM_NONBLOCKING {
      key->template drive_tail<Audit>(call, key->board_.board().element_drive_row());
      caught = key->catch_hammers();
    }
    /// Then the observer's stepped, the mics, the outputs, the balance, the telemetry and the observer's
    /// end (end_sample).
    template <bool Audit>
    void at_sample_end(int sample) noexcept BDSM_NONBLOCKING {
      obs.stepped(base + sample, Audit);
      key->template end_sample<Audit>(call, base + sample, e0, caught, &obs);
    }
  };
  /// The key's hooks at a participant bound above 1, its outputs trailing the cluster (the file comment's
  /// "The trailing output unit"; job_plan.hpp's TrailingJobHooks): the first three on the driver
  /// around each sample, trail on whichever participant claimed the unit, after_job on participant 0.
  /// process() and run_jobs, or open_job, set the call's plan, its observer and the job's first sample as
  /// JobHooks'; the unit reads them alone (set before the job, not written while it runs).
  struct TrailingHooks {
    BridgeKey* key = nullptr;  ///< the key (set where the key is made)
    Call call{};               ///< the process() call's plan (plan_call)
    int base = 0;              ///< the call's index of the running job's first sample
    SampleObserverRef obs{};   ///< the call's observer, or none
    double caught = 0.0;       ///< the energy the sample's catch booked (the driver's)

    /// Before the sample (before its host update and clock): the mics' carry, at the job's first (the unit
    /// reads it only behind that sample's capture); the cluster's energy (with Audit), captured; the
    /// observer's begin.
    template <bool Audit>
    void at_sample_begin(int sample) noexcept BDSM_NONBLOCKING {
      if (sample == 0) key->ready_radiation(call);
      if constexpr (Audit)
        key->captures_.cluster[static_cast<std::size_t>(sample)].e0 = key->cluster_.energy();
      observe_begin(&obs, base + sample, Audit);
    }
    /// After the sample's commit and tick: the catch (the FDN's step is the unit's).
    template <bool Audit>
    void after_tail(int /*sample*/) noexcept BDSM_NONBLOCKING {
      caught = key->catch_hammers();
    }
    /// Then the observer's stepped and the capture, which ends the sample for the unit.
    template <bool Audit>
    void at_sample_end(int sample) noexcept BDSM_NONBLOCKING {
      obs.stepped(base + sample, Audit);
      key->template capture_sample<Audit>(call, base + sample, sample, caught);
    }
    /// The trailing unit's sample: the FDN, the mics, the outputs.
    template <bool Audit>
    void trail(int sample) noexcept BDSM_NONBLOCKING {
      key->template trail_sample<Audit>(call, base + sample, sample);
    }
    /// After the job's samples: their balances and the observer's ends, in sample order.
    template <bool Audit>
    void after_job(int samples) noexcept BDSM_NONBLOCKING {
      key->template close_job<Audit>(call, base, samples, obs);
    }
  };

  void catch_hammer(double& dissipated) noexcept BDSM_NONBLOCKING {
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
  // The job path, last: the serial path's members stay where they were.
  JobHooks hooks_{this};  ///< the key's hooks in its cluster's jobs (bind_executor binds them)
  AssemblyJobs jobs_;     ///< each job's cap and the last refusal (bind_executor, set_job_participants)
  TrailingHooks trailing_hooks_{this};  ///< the hooks bound instead where the outputs trail (trailing_)
  Captures captures_;                   ///< the trailing unit's ring (empty without it)
  bool trailing_ = false;               ///< trails(spec_): the key's jobs run the outputs behind the cluster
};

}  // namespace bdsm
