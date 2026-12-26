#pragma once
// -- Assemblies / Dampers: each key's felt as data, and what the keys and pedals make of it -----------------
// OBJECT:    a key's damper as data, where its felt lies, how long it is, how soon it stills the string
//            (DamperKeySpec, with default_piano_damper's table, a placeholder); the functions that put it on
//            a string (damper_c_for_t60, configure_damper); and DamperDriver, which lets every felt press as
//            hard as the control layer says.
// INVARIANT: a string whose damper last got engagement e has the coefficient c = e (strength x c_full) from
//            the next host update on, a control tick's or lift_now()'s; a change costs one host update, and
//            a string that cannot take its c costs none; what the audio thread calls allocates nothing.
// ENFORCED:  test: test_dampers.cpp (the damped decay against exact eigenvalues, the driver against the
//            control layer, the energy balance while dampers move); test_dampers_review_r1.cpp to _r4.cpp
//            (the staging, the table's values); test_dampers_rt.cpp (no allocation); test_piano_turned.cpp
//            (the strength); static: BDSM_NONBLOCKING, by -Werror=function-effects in the tests where the
//            compiler has it.
// SEE:       resonators/cb_string.hpp (the dashpot inside a string's step); resonators/string_modes.hpp (a
//            felt's weights); control/control_layer.hpp (the engagement: which damper falls, when and how
//            far); junctions/cluster.hpp (host updates); junctions/block_damper.hpp (dampers on strings that
//            go in blocks); assemblies/piano.hpp (who uses all of it); ADR-0002, question 3 and rows B5, B8
//            to B11, B14 and B15 (the decisions).
//
// A damper is a felt that a key or a pedal lays on the strings. It has no physics of its own here: what it
// does to a string is a dashpot's work, which CBString has. The dashpot pulls against the string's motion
// under the felt with c times the speed there. That speed is an average over the felt's length, and a second
// point takes what the average leaves out, because a felt resists too where the string only turns about a
// node under it (DamperKeySpec::two_points; without it one point has the loss of both).
//
// So what is here is data and wiring:
//
//   a key's felt     its middle at 0.12 to 0.14 of the string's length; 60 mm long in the bass, 48 to 34 mm
//                    above it; no damper from F#6 on
//   its strength     c_full, with which partial 1 dies away by 60 dB in 0.5 s at A0 and in 0.1 s at F6, as
//                    damper_c_for_t60 counts it
//   how much of it   the control layer's engagement e, from 0 (lifted) to 1 (down on the string): the key,
//                    the sustain pedal and its half way, the sostenuto, the fall after a release
//   the driver       c = e c_full on every string of the damper, times a factor for all of them that a
//                    player may turn (set_strength)
//
// When a change takes hold. At a control tick the driver stages the strings whose c is to change, and before
// the next sample the cluster takes them all together: everything in a string's step that has c in it changes
// in the same update, and the energy balance closes across it. From tick to tick c stands still. Only a
// note-on cannot wait for a tick: its damper goes up at its own sample (lift_now).
//
// None of it is about pianos alone. A damper is a list of strings with a c_full for each; a hand on a drum
// would be another.

#include <cstddef>
#include <cstdint>
#include <span>

#include "bdsm/assemblies/piano_model.hpp"
#include "bdsm/config.hpp"
#include "bdsm/control/control_layer.hpp"
#include "bdsm/junctions/cluster.hpp"
#include "bdsm/resonators/cb_string.hpp"
#include "bdsm/resonators/string_modes.hpp"
#include "bdsm/rt/arena.hpp"

namespace bdsm {

/// One key's damper (ADR-0002 Q3's table columns; placeholders, all parameters). The defaults are A0's.
struct DamperKeySpec {
  bool has_damper = true;  ///< has_damper (false from F#6, B14)
  double position = 0.12;  ///< damper_pos: felt centre, fraction of L
  double width_m = 0.060;  ///< damper_width_m: the felt's length along the string [m]
  /// damper_t60_s: damped T60 of partial 1 [s] in the per-mode reading (damper_c_for_t60).
  double t60_s = 0.5;
  /// The felt's weights scaled for the trapezoidal rule (warp_compensate_port): the damped
  /// partials then decay as the continuous damped string's (ADR-0002 step A3's measurement; with
  /// false, the felt's weights as they are, the upper partials of the treble decay up to 3 times
  /// too slowly).
  bool compensate_warping = true;
  /// The felt is felt by the string at two points, its mean motion and what that leaves (set_loss_span_pair),
  /// not at one that has the loss of both (set_loss_span_port). A key or piano that builds its strings from
  /// this then gives them a port more. False: the one point, a little cheaper, which ties the partials
  /// together as a real felt does not.
  bool two_points = true;

  /// The interior ports it takes on each string: 0 without a damper, else its points.
  [[nodiscard]] constexpr int ports() const noexcept { return has_damper ? (two_points ? 2 : 1) : 0; }
};

/// The placeholder table: position from 0.12 L at A0 (21) to 0.14 L at F6 (89), linear in the
/// note; T60 geometric from 0.5 s at A0 to 0.1 s at F6, 0.5 (0.2)^((note - 21) / 68); no damper from
/// F#6 (90). Notes are clamped into 21..108.
///
/// The felt: 60 mm on the bass bridge's strings, which are wound (A0 to E2 of the grand of 211 cm), then 48
/// mm on the first plain ones (first_treble_note) falling evenly to 34 mm at F6 (for a piano that has dampers
/// above F6, half as long per octave, so that it fits the shorter strings). Those are two felts
/// in line of the lengths sold for grands: wedges of 25 to 30 mm for the wound strings, pads of 24 to 17 mm
/// above. That one damper carries two of them is read off the numbers in a set (60 wedges for some 30 notes,
/// 84 pads for some 40), and no maker says so. If it were one, the widths here would be half, and one would
/// hear it in the bass after a dry chord: the longest partial of a damped string would ring for 2.9 s instead
/// of 0.8 (ADR-0002, question 3, amended 2026-12-23). A damper that felt the average alone would let a
/// partial ring on for more than 10 s on 25 of the 69 damped keys.
DamperKeySpec default_piano_damper(int midi_note, PianoModel model = PianoModel::grand_211) noexcept;

/// The full damper coefficient c [kg/s] of a string: partial 1's decay rate in the per-mode
/// reading, sigma_1 + c w_1^2 / (2 m) with m its mass (string_partial) and w_1 the root mean square
/// of mode 1 at `position` over width_m (span_rms_weight), equals ln(1000) / t60_s. 0 when the string's
/// own decay is already that fast; 0 for a t60_s that is not finite and positive or a span that does
/// not fit on the string (string_span_wound). (The real damped string's partial 1 decays at another rate: the
/// dashpot is not diagonal; ADR-0002 Q3 quotes how far.)
double damper_c_for_t60(const StringPhysics& s, double position, double width_m, double t60_s) noexcept;

/// Make interior port `port` of a configured string the damper felt of `spec`: its weights
/// (set_loss_span_port, which re-prepares the string; scaled by warp_compensate_port when
/// spec.compensate_warping), the dashpot on it, and its coefficient at
/// c_full_kg_s (engaged, as ControlLayer::reset() leaves every damper). With `pair` ports `port` and `port` +
/// 1 are the felt's two points (set_loss_span_pair); the caller says so, whose string has the ports, as
/// spec.two_points asks. Before Cluster::prepare.
/// invalid_argument for a spec without a damper, a port out of range or a span that does not
/// fit; the string's prepare() status otherwise.
template <class T>
Status configure_damper(CBString<T>& str, const StringPhysics& s, int port, const DamperKeySpec& spec,
                        double c_full_kg_s, bool pair = false) noexcept {
  if (!spec.has_damper || !(c_full_kg_s >= 0.0) || !std::isfinite(c_full_kg_s))
    return Status::invalid_argument;
  if (pair) {
    if (Status st = set_loss_span_pair(str, s, port, spec.position, spec.width_m); st != Status::ok)
      return st;
    if (spec.compensate_warping)
      for (int p = port; p < port + 2; ++p) warp_compensate_port(str.bank(), p);
    if (Status st = str.set_dashpot_port(port, true); st != Status::ok) return st;
    if (Status st = str.prepare(); st != Status::ok) return st;
    return str.set_dashpot(c_full_kg_s);
  }
  if (Status st = str.set_dashpot_port(port); st != Status::ok) return st;
  if (Status st = set_loss_span_port(str, s, port, spec.position, spec.width_m); st != Status::ok) {
    (void)str.set_dashpot_port(-1);
    return st;
  }
  if (spec.compensate_warping) {
    warp_compensate_port(str.bank(), port);
    if (Status st = str.prepare(); st != Status::ok) return st;
  }
  return str.set_dashpot(c_full_kg_s);  // the eliminated Z, G and Y at c
}

/// Drives the dashpots of a Cluster's strings from the control layer's damper engagement (the
/// overview). Damper d acts on the strings added with add_string(d, ...); engagement e
/// in [0, 1] (0 lifted, 1 resting) gives each of them c = e c_full, times strength(). The driver owns the
/// cluster's commit hook while attached, and its bounds hold only while the hook is its own: a change of
/// engagement costs one host update, a string that cannot take its c none (blocked), and a
/// commit failing at its tick that one (set_engagement). The cluster has one hook: another
/// client's installed after attach() (Cluster::set_string_commit_hook replaces it), or the hook
/// cleared, voids them unnoticed. The driver's commits then never run and its changed strings
/// never settle: each frame stages them again and each control tick spends a host update on
/// them, for as long as frames come, and neither commits(), failed_commits() nor blocked()
/// shows it. That is outside the driver's contract: two clients of the hook need a dispatcher.
///
/// Real time: init and add_string run off the audio thread; on_tick, set_engagement, lift_now
/// and the hook are allocation-free and BDSM_NONBLOCKING.
template <class T>
class DamperDriver {
 public:
  DamperDriver() noexcept = default;
  DamperDriver(const DamperDriver&) = delete;
  DamperDriver& operator=(const DamperDriver&) = delete;

  /// Arena bytes init needs for a cluster of `strings` strings and `dampers` dampers.
  static std::size_t required_bytes(int strings, int dampers) noexcept {
    const auto s = static_cast<std::size_t>(strings > 0 ? strings : 0);
    const auto d = static_cast<std::size_t>(dampers > 0 ? dampers : 0);
    return Arena::bytes_for<CBString<T>*>(s) + 3 * Arena::bytes_for<double>(s) + Arena::bytes_for<int>(s) +
           Arena::bytes_for<int>(d) + Arena::bytes_for<double>(d) + Arena::bytes_for<std::uint8_t>(d) +
           Arena::bytes_for<std::uint8_t>(s);
  }

  /// Carve the tables for `strings` cluster strings (the cluster's string capacity, or more) and
  /// `dampers` dampers, every damper engaged and empty. invalid_argument for a negative count;
  /// out_of_memory if the arena is full (the driver is then empty).
  Status init(Arena& arena, Cluster<T>& cluster, int strings, int dampers) noexcept {
    reset();
    if (strings < 0 || dampers < 0) return Status::invalid_argument;
    const auto s = static_cast<std::size_t>(strings);
    const auto d = static_cast<std::size_t>(dampers);
    str_ = arena.alloc<CBString<T>*>(s);
    c_full_ = arena.alloc<double>(s);
    target_ = arena.alloc<double>(s);
    applied_ = arena.alloc<double>(s);
    next_ = arena.alloc<int>(s);
    first_ = arena.alloc<int>(d);
    engagement_ = arena.alloc<double>(d);
    unsettled_ = arena.alloc<std::uint8_t>(d);
    blocked_ = arena.alloc<std::uint8_t>(s);
    if (arena.failed()) {
      reset();
      return Status::out_of_memory;
    }
    for (std::size_t i = 0; i < s; ++i) {
      str_[i] = nullptr;
      next_[i] = -1;
      blocked_[i] = 0;
    }
    for (std::size_t i = 0; i < d; ++i) {
      first_[i] = -1;
      engagement_[i] = 1.0;
      unsettled_[i] = 0;
    }
    cluster_ = &cluster;
    n_strings_ = strings;
    n_dampers_ = dampers;
    return Status::ok;
  }

  /// Damper `damper` acts on cluster string `string` (the CBString str, configured with a dashpot
  /// port: configure_damper) with full coefficient c_full_kg_s >= 0. The string's dashpot is set
  /// to the damper's current engagement times c_full. Off the audio thread, before
  /// Cluster::prepare(). invalid_argument for an index out of range, a string added before, a
  /// string without a dashpot port or a bad c_full.
  Status add_string(int damper, int string, CBString<T>* str, double c_full_kg_s) noexcept {
    if (damper < 0 || damper >= n_dampers_ || string < 0 || string >= n_strings_ || str == nullptr)
      return Status::invalid_argument;
    const auto si = static_cast<std::size_t>(string);
    if (str_[si] != nullptr || str->dashpot_port() < 0 || !(c_full_kg_s >= 0.0) ||
        !std::isfinite(c_full_kg_s))
      return Status::invalid_argument;
    const double c = engagement_[static_cast<std::size_t>(damper)] * (strength_ * c_full_kg_s);
    if (Status st = str->set_dashpot(c); st != Status::ok) return st;
    str_[si] = str;
    c_full_[si] = c_full_kg_s;
    target_[si] = c;
    applied_[si] = c;
    next_[si] = first_[static_cast<std::size_t>(damper)];
    first_[static_cast<std::size_t>(damper)] = string;
    return Status::ok;
  }

  /// Install the commit hook on the cluster (it replaces any other hook). It must stay the
  /// cluster's hook while the driver runs (the class comment says what happens otherwise).
  void attach() noexcept { cluster_->set_string_commit_hook(&DamperDriver::commit, this); }

  /// Tier B (ADR-0002 Q3): take a control frame's engagements. Each damper whose engagement
  /// differs from the driver's stages its strings' new c for the next control tick (the frame's
  /// own: a ControlLayer emits it before its sample is rendered). The comparison is with the
  /// driver's state, not ControlFrame::changed, so a lift_now between two equal frames is
  /// undone; and a damper whose strings have not all taken their c yet (a staged change the
  /// cluster dropped: Cluster::prepare(), a failed update, staging refused while unprepared) stages
  /// them again with the next frame, except a string that cannot take its c (blocked: no host
  /// update is spent on it). O(dampers + strings changed).
  void on_tick(const ControlFrame& f) noexcept BDSM_NONBLOCKING {
    const int n = f.num_dampers < n_dampers_ ? f.num_dampers : n_dampers_;
    for (int d = 0; d < n; ++d) (void)set_engagement(d, f.engagement[d]);
  }

  /// Every damper's strength, a finite factor >= 0 on its strings' full coefficients (1 after init): from
  /// here on c = e (factor c_full). It reaches the strings as a change of engagement does: each damper stages
  /// its strings with its next set_engagement(), whatever engagement that gives. A factor that is none
  /// changes nothing and returns false. O(dampers).
  bool set_strength(double factor) noexcept BDSM_NONBLOCKING {
    if (!(factor >= 0.0) || !std::isfinite(factor)) return false;
    if (factor == strength_) return true;
    strength_ = factor;
    for (std::uint8_t& u : unsettled_) u = 1;  // so that each damper looks at its strings again
    return true;
  }

  /// Stage damper d's engagement e (clamped into [0, 1]) for the next host update: c = e c_full (times
  /// strength()) for each of its strings whose applied c differs from it. A damper last set to e runs again
  /// only while one of its strings has not taken its c (the driver's commit hook sets applied =
  /// target; with another hook installed nothing does: the class comment): those are staged
  /// again (staging is idempotent: a hook staged twice runs once). A string whose
  /// dashpot cannot take a c now (CBString::set_dashpot would refuse it: no dashpot port, the port
  /// removed after add_string, or a bank that is not prepared) is not staged, since its commit
  /// would fail at every tick and cost a host update each time: it stays unsettled and is
  /// reported (blocked, blocked_strings), and is staged with the first frame after it can take
  /// its c again. Returns the strings staged (0 if nothing changed or d is out of range).
  int set_engagement(int damper, double e) noexcept BDSM_NONBLOCKING {
    if (damper < 0 || damper >= n_dampers_ || !(e == e)) return 0;
    e = e < 0.0 ? 0.0 : (e > 1.0 ? 1.0 : e);
    const auto du = static_cast<std::size_t>(damper);
    if (e == engagement_[du] && unsettled_[du] == 0) return 0;
    engagement_[du] = e;
    int staged = 0;
    bool unsettled = false;
    for (int s = first_[du]; s >= 0; s = next_[static_cast<std::size_t>(s)]) {
      const auto si = static_cast<std::size_t>(s);
      const double c = e * (strength_ * c_full_[si]);
      target_[si] = c;  // a string staged before with another target keeps its stage
      const bool settled = c == applied_[si];
      const bool blocked = !settled && !takes_c(si);
      set_blocked(si, blocked);
      if (settled) continue;
      unsettled = true;  // until its commit: checked again with the next frame
      if (!blocked && cluster_->stage_string_update(s) == Status::ok) ++staged;
    }
    unsettled_[du] = unsettled ? 1 : 0;
    return staged;
  }

  /// B5: lift damper d now (engagement 0) and apply the host update at once, at the note-on
  /// sample, before the hammer is thrown. Every other staged change is applied with it. The
  /// status of Cluster::apply_host_updates (ok if nothing changed).
  Status lift_now(int damper) noexcept BDSM_NONBLOCKING {
    (void)set_engagement(damper, 0.0);
    return cluster_->apply_host_updates();
  }

  /// How many dampers it drives.
  [[nodiscard]] int dampers() const noexcept { return n_dampers_; }
  /// Damper d's engagement as last set (1 after init).
  [[nodiscard]] double engagement(int damper) const noexcept {
    return (damper >= 0 && damper < n_dampers_) ? engagement_[static_cast<std::size_t>(damper)] : 1.0;
  }
  /// The factor on every full coefficient (set_strength).
  [[nodiscard]] double strength() const noexcept { return strength_; }
  /// String s's full coefficient [kg/s], as it was added (0 for a string no damper drives).
  [[nodiscard]] double full(int string) const noexcept {
    return driven(string) ? c_full_[static_cast<std::size_t>(string)] : 0.0;
  }
  /// The coefficient that its last commit gave it [kg/s] (0 for a string no damper drives).
  [[nodiscard]] double applied(int string) const noexcept {
    return driven(string) ? applied_[static_cast<std::size_t>(string)] : 0.0;
  }
  /// The coefficient that its damper's last set_engagement asked for [kg/s], which it has once its commit has
  /// run: for whoever carries the string's motion elsewhere meanwhile (the piano in blocks).
  [[nodiscard]] double wanted(int string) const noexcept BDSM_NONBLOCKING {
    return string >= 0 && string < n_strings_ ? target_[static_cast<std::size_t>(string)] : 0.0;
  }
  /// Commits the hook has made: each sets one string's dashpot.
  [[nodiscard]] std::uint64_t commits() const noexcept { return commits_; }
  /// Those of them whose set_dashpot refused the c: the string could not take it any more at the tick. It is
  /// then blocked from the next frame on, not staged again at every tick.
  [[nodiscard]] std::uint64_t failed_commits() const noexcept { return failed_commits_; }
  /// Whether string s was found blocked by its damper's last frame: its c differs from its
  /// target and its dashpot cannot take a c (no dashpot port, or its bank is not prepared), so
  /// it is not staged (set_engagement). blocked_strings() counts such strings.
  [[nodiscard]] bool blocked(int string) const noexcept {
    return driven(string) && blocked_[static_cast<std::size_t>(string)] != 0;
  }
  /// How many strings are blocked().
  [[nodiscard]] int blocked_strings() const noexcept { return n_blocked_; }

  /// The commit hook: string s's dashpot takes its target c (strings no damper drives are left
  /// as they are).
  static void commit(void* ctx, int s) noexcept BDSM_NONBLOCKING {
    auto* self = static_cast<DamperDriver*>(ctx);
    if (!self->driven(s)) return;
    const auto si = static_cast<std::size_t>(s);
    if (self->str_[si]->set_dashpot(self->target_[si]) == Status::ok)
      self->applied_[si] = self->target_[si];
    else
      ++self->failed_commits_;
    ++self->commits_;
  }

 private:
  /// Some damper drives string s: add_string took it.
  [[nodiscard]] bool driven(int s) const noexcept {
    return s >= 0 && s < n_strings_ && str_[static_cast<std::size_t>(s)] != nullptr;
  }
  /// Whether string si's dashpot can take a c now: what CBString::set_dashpot requires of the
  /// string (a c from set_engagement is always finite and >= 0).
  [[nodiscard]] bool takes_c(std::size_t si) const noexcept BDSM_NONBLOCKING {
    return str_[si]->dashpot_port() >= 0 && str_[si]->bank().prepared();
  }
  /// String si is blocked from now on, or is not; the count goes with it.
  void set_blocked(std::size_t si, bool b) noexcept BDSM_NONBLOCKING {
    if ((blocked_[si] != 0) == b) return;
    blocked_[si] = b ? 1 : 0;
    n_blocked_ += b ? 1 : -1;
  }
  /// As constructed: no cluster, no strings, no dampers.
  void reset() noexcept {
    cluster_ = nullptr;
    n_strings_ = n_dampers_ = 0;
    commits_ = failed_commits_ = 0;
    n_blocked_ = 0;
    strength_ = 1.0;
    str_ = {};
    c_full_ = target_ = applied_ = engagement_ = {};
    next_ = first_ = {};
    unsettled_ = {};
    blocked_ = {};
  }

  Cluster<T>* cluster_ = nullptr;     ///< whose strings they are
  int n_strings_ = 0;                 ///< the strings it has room for, by the cluster's index
  int n_dampers_ = 0;                 ///< dampers()
  int n_blocked_ = 0;                 ///< blocked_strings()
  std::uint64_t commits_ = 0;         ///< commits()
  std::uint64_t failed_commits_ = 0;  ///< failed_commits()
  double strength_ = 1.0;             ///< the factor on every c_full (set_strength)
  // Per string: which it is (null: no damper drives it), and its three coefficients [kg/s]: at full strength,
  // what set_engagement last asked for, what the last commit gave it.
  std::span<CBString<T>*> str_;
  std::span<double> c_full_, target_, applied_;
  // A damper's strings in a chain: first_ has a damper's first string, next_ a string's next one (-1: none).
  std::span<int> next_;
  std::span<int> first_;
  std::span<double> engagement_;  ///< per damper: engagement()
  /// Per damper: 1 while one of its strings may not have taken its target c (set_engagement), or the strength
  /// has changed since it last looked (set_strength).
  std::span<std::uint8_t> unsettled_;
  /// Per string: 1 while blocked (blocked()).
  std::span<std::uint8_t> blocked_;
};

}  // namespace bdsm
