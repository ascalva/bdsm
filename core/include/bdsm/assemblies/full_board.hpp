#pragma once
// -- Assemblies / FullBoard: the full soundboard, from its table to the modes the engine steps --------------
// OBJECT:    the soundboard with its bridges at one sample rate: every mode of its table that the rate can
//            carry, with a pair of ports for each of the piano's strings, and a few hundred modes more that
//            stand for all those above; as the BoardDescription that a TwoAxisBridge is built from.
// INVARIANT: at rest every string's place gives as much as the table says, wherever that can be had without
//            a source of energy; at its own resonance every mode that a string can meet moves the ports and
//            takes power from them as the table's does, and every carried mode reaches the microphones so,
//            but for one that the table itself wants exact at rest; nothing here can create energy, whatever
//            the table holds, since a string pushes and reads each mode through one and the same weight.
// ENFORCED:  test: test_full_board.cpp (the give at rest, a mode's size and phase at its resonance, the
//            ports' order, what a damaged table does); test_mode_roles.cpp (the energy balance of a bank with
//            such modes); structural (one weight for the push and the answer; the description carries its
//            sample rate, and the bridge refuses another).
// SEE:       tools/bdsmtools/fem/board_table.py (the table: what each array means); tables/mode_table.hpp
// (the
//            file); bridge.hpp (BoardDescription, TwoAxisBridge); mode_design.hpp (a mode's level, and
//            roles); ADR-0004 3.3 and 4.2 and its questions 1, 4, 5 and 10; ADR-0005 5.4.
//
// What it is. The simple board (board_standin.hpp) carries 81 modes and pushes the strings of a stretch of
// bridge together. This one has the bridges as beams and every mode up to the top of the band, some
// thousands, and each of the piano's strings stands where it stands, so no two of them feel quite the same
// bridge. The table comes from the Python tools and knows nothing of sample rates. Here it meets one.
//
// Ports. String s of the table has two: the bridge's motion there along the board's normal, port s, and
// across the strings, port S + s, with S strings in all. That is the numbering of a TwoAxisBridge whose
// "segments" are the strings (bridge.hpp), and so this class only fills in a BoardDescription.
//
// Three things depend on the sample rate fs = 1 / T.
//
// 1. Which modes. Those below 0.45 fs, the engine's limit for a board's modes. The table must be complete up
//    to there, or up to 21.6 kHz where that is lower: a computed board ends there at every sample rate (the
//    owner, 2026-12-24), since no string shakes it above 16 kHz and nobody hears what lies higher. A table
//    that ends lower still would leave a gap that no spring can stand for. The table has each mode's
//    frequency without its loss, omega_0, so that m omega_0^2 is its stiffness; with its decay sigma it
//    swings at sqrt(omega_0^2 - sigma^2), which is the frequency that the engine is given. (Less than a
//    thousandth of a semitone lower; but the give at rest of the lowest modes is thousands of times what
//    step 3 looks for.)
//
// 2. How strongly each is driven and heard (ADR-0004's question 10). The engine steps a mode with the
//    trapezoidal rule, at frequencies chosen so that it sounds at the right pitch and dies away at the right
//    rate (mode_design.hpp). Its answer is then too weak at its own resonance: the port's velocity by the
//    factor 1 / g_n^2, with
//
//      g_n = sqrt(1 + (T Omega_n / 2)^2)  ( = 1 / cos x_n without loss, x_n = pi f_n / fs )
//
//    and Omega_n^2 = stiffness / mass as the design gives them. At 48 kHz a tenth of the answer is missing at
//    5 kHz and three quarters at 16 kHz, and the treble would ring too long. So every port weight is
//    multiplied by g_n, once for the push and once for the answer. The microphones read a mode's velocity as
//    the mean of a step's two ends, which wants the same g_n, and its acceleration as their difference over
//    T, which wants x_n / sin x_n (bridge.hpp's radiate).
//
//    The price is paid far below the resonance, where every such mode, a low one or a high one, gives about
//    w^2 T^2 / (12 m) too much: thousands of them together 1 to 4 nm/N at a string's place up and down, and 2
//    to 10 across. For a mode above the strings' last partial (kStringsEndHz) that would be a price for
//    nothing, since no string has a partial at its resonance. Such a mode has the exact give at rest instead,
//    w^2 / (m omega_n^2) (ModeRole::quasistatic), with g_n = 1. Its resonance is then too weak at the ports,
//    by (sin x_n / x_n)^2, and the microphones make up for what a push at a string's place loses by that:
//    without loss their weights are multiplied by (x_n / sin x_n)^2 in all for the velocity, and by
//    (x_n / sin x_n)^3 cos x_n for the acceleration, so that the push is heard as through a mode at its level
//    at resonance. In this way, on the plate of 2026-12-23, C8's third partial loses at most 5% too much to
//    the board and is right within 0.06 cent; with every mode at its level at resonance it was 12% and 0.11
//    cent (question 10's amendment of that day).
//
//    A mode that the table itself wants exact at rest (its byte in mode.role) is one that nothing drives near
//    its resonance. It is stepped, driven and heard with the table's numbers as they are.
//
// 3. The spring that stands for everything above (question 5, and ADR-0005 5.4). A mode above 0.45 fs still
//    gives a little under a slow push, and hundreds of them together shift the partials of the treble. The
//    table has the whole give at rest, C [m/N], over all 2 S ports. The carried modes hold a part of it: mode
//    n, as it is stepped, gives w_an w_bn / k_n between the ports a and b, k_n = m_n Omega_n^2. The rest,
//
//      R = C - sum_n w_n w_n^T / k_n,
//
//    is a compliance too, and taken apart into its principal directions (symmetric_eigen.hpp),
//    R = sum_k l_k z_k z_k^T, it is a set of springs that do not know of each other. Springs with l_k < 0
//    would give energy, so they are left out: at rest the board is then exact in all other directions. They
//    are what step 2's price adds up to where the modes above 0.45 fs do not cover it: in the smooth motions
//    of many neighboring places at once. (Some fifty of the piano's 472 directions give nothing but rounding,
//    of either sign, and are dropped.)
//
//    Each remaining spring becomes one mode more: at 0.449 fs, with the weights sqrt(l_k k) z_k and the
//    stiffness at rest k that its role promises (ModeRole::quasistatic), so that at rest it gives exactly
//    l_k z_k z_k^T; and dying away by 60 dB in 10 ms. A spring without mass between two moving parts would
//    ring just below half the sample rate for seconds, by the trapezoidal rule; this one falls silent
//    (ADR-0004 3.3's note of 2026-12-23).
//
// Low sample rates. Below 35.6 kHz, 0.449 fs lies under 16 kHz, so the spring's modes come to lie among the
// strings' partials, which they then damp and shift: at 32 kHz C8's third partial is a tenth and 0.17 cent
// off on a made-up board. The piano's rates are 44.1 kHz and up.
//
// Memory. The description's weights are 2 S numbers for every mode, 30 MB for the board at 48 kHz, and the
// bridge copies them. So give this object an arena of its own, build the bridge, and let both go.
//
// Another way in. A board may also come from somebody who has worked out every mode at every string for one
// sample rate already (GivenBoard): the live board does, written out for a render that goes sample by sample
// (live_board.hpp). Then none of the three steps is done here.
//
// Not here: reading the file (tables/mode_table.hpp, and the caller), the steps in time (modal_bank.hpp), the
// strings' own side of the coupling (ADR-0004's question 9).

#include <algorithm>
#include <cmath>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <numbers>
#include <span>

#include "bdsm/assemblies/bridge.hpp"
#include "bdsm/config.hpp"
#include "bdsm/fp.hpp"
#include "bdsm/la/symmetric_eigen.hpp"
#include "bdsm/resonators/mode_design.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/tables/mode_table.hpp"

namespace bdsm {

/// One mode of a board as a BoardDescription has it (bridge.hpp).
struct ModeGiven {
  double freq_hz = 0.0;             ///< at which it swings
  double decay_per_s = 0.0;         ///< sigma
  double mass_kg = 0.0;             ///< of the shape that the weights sample
  ModeRole role = ModeRole::plain;  ///< where its level is exact
};
/// A board whose modes are worked out for one sample rate, each with its weight at every string's end, as
/// FullBoard::init_from takes it: strings key by key from the bass, ends s up and down and S + s across.
template <class S>
concept GivenBoard = requires(const S& s, int i, double* w) {
  { s.fs() } -> std::convertible_to<double>;
  { s.strings() } -> std::same_as<int>;
  { s.string_of(i, i) } -> std::same_as<int>;  // of a note and its unison; -1: none
  { s.modes() } -> std::same_as<int>;
  { s.mode(i) } -> std::same_as<ModeGiven>;
  s.weights(i, w);  // of end i: a number for each mode
  { s.mics() } -> std::same_as<int>;
  { s.mic_place_m(i) } -> std::same_as<const double*>;
  { s.mic_acceleration(i, i) } -> std::same_as<double>;  // of a microphone and a mode
  { s.mic_velocity(i, i) } -> std::same_as<double>;
};

/// The full soundboard at one sample rate (the overview). Plan time throughout: made in an arena, read once
/// by TwoAxisBridge::init, and then no longer needed. One thread at a time.
class FullBoard {
 public:
  /// The spring's modes: their frequency as a share of the sample rate (a board's modes end below 0.45 of
  /// it), and the time in which they fall by 60 dB [s].
  static constexpr double kSpringAt = 0.449;
  static constexpr double kSpringT60S = 0.010;
  /// A direction of the spring that gives less than this share of what the board's softest place gives is
  /// rounding, and is dropped.
  static constexpr double kSpringLeast = 1e-13;
  /// A table contradicts itself, and is refused, if its carried modes alone give more than its compliance by
  /// this share at some place (static_error). Tables of board_table.py come to 0.05 to 0.12.
  static constexpr double kMostStaticError = 1.0;
  /// Strings that one key may have.
  static constexpr int kMaxUnison = 3;

  /// No string has a partial above this [Hz]: the end of their banks (StringPhysics::max_freq_hz). The
  /// board's modes above it are exact at rest (step 2).
  static constexpr double kStringsEndHz = 16000.0;
  /// A computed board's modes may end here at every sample rate [Hz] (the overview, 1): 0.45 of 48 kHz.
  static constexpr double kModesEndHz = 21600.0;
  /// init()'s level_to_hz for a board all of whose modes are at their level at resonance: to measure what
  /// kStringsEndHz is good for.
  static constexpr double kEveryMode = std::numeric_limits<double>::infinity();

  /// What became of the table at this sample rate.
  struct Report {
    int carried = 0;  ///< the table's modes below 0.45 fs, all carried
    int spring = 0;   ///< the modes that stand for the spring
    int refused = 0;  ///< the directions left out because they would give energy
    /// The least of all directions' gives [m/N]; below 0, the worst of those left out.
    double least_m_n = 0.0;
    /// How much more than the table says the worst place gives at rest because of them, as a share of what
    /// it gives.
    double static_error = 0.0;
  };

  FullBoard() noexcept = default;
  FullBoard(const FullBoard&) = delete;
  FullBoard& operator=(const FullBoard&) = delete;

  /// The first array of the table that is missing, of the wrong shape or holds a value that no board can
  /// have, or nullptr: the arrays of board_table.py that this class reads (its names and shapes), with at
  /// least one mode and one string, frequencies above 0 in ascending order, decays from 0 to below 2 pi f (a
  /// mode that swings), masses > 0, known roles, a symmetric compliance, the strings key by key from the
  /// bass, and at most kMaxBoardMics microphones. Whether the numbers belong together is not looked at here.
  [[nodiscard]] static const char* invalid_table_field(const ModeTable& t) noexcept {
    const TableArray to = t.find("mode.complete_to_hz");
    if (!to.is(1, 1) || !(to.number(0) > 0.0)) return "mode.complete_to_hz";
    const TableArray f = t.find("mode.freq_hz");
    const std::size_t n = f.rows;
    if (n < 1 || !f.is(n, 1)) return "mode.freq_hz";
    const TableArray d = t.find("mode.decay_per_s"), m = t.find("mode.mass_kg"), r = t.find("mode.role");
    if (!d.is(n, 1)) return "mode.decay_per_s";
    if (!m.is(n, 1)) return "mode.mass_kg";
    if (!r.is_bytes(n)) return "mode.role";
    double last = 0.0;
    for (std::size_t i = 0; i < n; ++i) {
      if (!(f.number(i) > 0.0) || !(f.number(i) >= last) || !std::isfinite(f.number(i)))
        return "mode.freq_hz";
      last = f.number(i);
      // Asked as carry() works it out, so that no mode passes here and stands still there.
      if (!(d.number(i) >= 0.0) || !(d.number(i) / (2.0 * std::numbers::pi) < f.number(i)))
        return "mode.decay_per_s";
      if (!(m.number(i) > 0.0) || !std::isfinite(m.number(i))) return "mode.mass_kg";
      if (!valid(static_cast<ModeRole>(r.byte(i)))) return "mode.role";
    }
    const TableArray note = t.find("string.note"), unison = t.find("string.unison");
    const std::size_t s = note.rows;
    if (s < 1 || !note.is_bytes(s)) return "string.note";
    if (!unison.is_bytes(s)) return "string.unison";
    for (std::size_t i = 0; i < s; ++i) {
      const int key = note.byte(i) - kBoardDescriptionLowNote;
      if (key < 0 || key >= kBoardDescriptionKeys) return "string.note";
      const bool same_key = i > 0 && note.byte(i) == note.byte(i - 1);
      if (i > 0 && note.byte(i) < note.byte(i - 1)) return "string.note";
      if (unison.byte(i) != (same_key ? unison.byte(i - 1) + 1 : 0) || unison.byte(i) >= kMaxUnison)
        return "string.unison";
    }
    // Two directions a string, or a third along it, which is not read.
    const TableArray w = t.find("port.weight"), c = t.find("port.compliance");
    if (!w.is(2 * s, n) && !w.is(3 * s, n)) return "port.weight";
    if (!c.is(w.rows, w.rows)) return "port.compliance";
    for (std::size_t p = 0; p < 2 * s; ++p) {
      for (std::size_t i = 0; i < n; ++i)
        if (!std::isfinite(w.number(p, i))) return "port.weight";
      if (!(c.number(p, p) >= 0.0)) return "port.compliance";
      for (std::size_t q = 0; q <= p; ++q)
        if (!std::isfinite(c.number(p, q)) || c.number(p, q) != c.number(q, p)) return "port.compliance";
    }
    const TableArray a = t.find("mic.acceleration"), v = t.find("mic.velocity"), at = t.find("mic.place_m");
    if (a.rows > static_cast<std::size_t>(kMaxBoardMics) || !a.is(a.rows, n)) return "mic.acceleration";
    if (!v.is(a.rows, n)) return "mic.velocity";
    if (!at.is(a.rows, 3)) return "mic.place_m";
    for (std::size_t i = 0; i < a.rows; ++i)
      for (std::size_t j = 0; j < 3; ++j)
        if (!std::isfinite(at.number(i, j))) return "mic.place_m";
    for (std::size_t i = 0; i < a.rows; ++i)
      for (std::size_t j = 0; j < n; ++j) {
        if (!std::isfinite(a.number(i, j))) return "mic.acceleration";
        if (!std::isfinite(v.number(i, j))) return "mic.velocity";
      }
    return nullptr;
  }

  /// How far up a table must have every mode for a board at the sample rate fs [Hz]: 0.45 of it, and no
  /// farther than kModesEndHz.
  [[nodiscard]] static double needed_to_hz(double fs) noexcept { return std::min(0.45 * fs, kModesEndHz); }

  /// Whether a table goes as far as needed_to_hz(fs), so that a board can be made of it at the sample rate fs
  /// [Hz], if invalid_table_field() takes it. False for a rate that is not above 0, and for a table that does
  /// not say how far it goes.
  [[nodiscard]] static bool reaches(const ModeTable& t, double fs) noexcept {
    const TableArray to = t.find("mode.complete_to_hz");
    // A table that ends just there is complete, whatever the rounding of the product.
    return fs > 0.0 && to.is(1, 1) && to.number(0) >= needed_to_hz(fs) * (1.0 - 1e-12);
  }

  /// Arena bytes that init() takes for the table at fs; 0 for a table that invalid_table_field() refuses, a
  /// rate that is not above 0, or a table that carries no mode there.
  [[nodiscard]] static std::size_t required_bytes(const ModeTable& t, double fs) noexcept {
    if (!(fs > 0.0) || !std::isfinite(fs) || invalid_table_field(t) != nullptr) return 0;
    const Size z = size_of(t, fs);
    if (z.carried == 0) return 0;
    const std::size_t all = z.carried + z.ports;
    return 3 * Arena::bytes_for<double>(all) + Arena::bytes_for<ModeRole>(all) +
           Arena::bytes_for<double>(z.ports * all) + 2 * Arena::bytes_for<double>(z.mics * all) +
           Arena::bytes_for<double>(z.ports * z.ports) + 3 * Arena::bytes_for<double>(z.ports) +
           Arena::kAlign;
  }

  /// Make the board of table t at the sample rate fs [Hz] (the overview's three steps). A mode above
  /// level_to_hz [Hz], which must not be below any partial of the strings, is exact at rest at the ports
  /// instead of at its resonance (step 2). invalid_argument for a table that invalid_table_field() refuses,
  /// for one that does not go up to needed_to_hz(fs), for one without a mode below 0.45 fs, for one whose
  /// compliance cannot be that of its modes (kMostStaticError), for a mode of next to no frequency, which
  /// mode_design.hpp refuses, and for a rate that is no rate or a level_to_hz that is not a number;
  /// out_of_memory for a small arena; unstable if the spring could not be taken apart, for numbers near the
  /// end of double's range. Any of them leaves the board not ready(). How far off a board that passes is at
  /// rest, report() says.
  Status init(Arena& arena, const ModeTable& t, double fs, double level_to_hz = kStringsEndHz) noexcept {
    ready_ = false;
    report_ = {};
    if (!(fs > 0.0) || !std::isfinite(fs) || std::isnan(level_to_hz) || invalid_table_field(t) != nullptr)
      return Status::invalid_argument;
    if (!reaches(t, fs)) return Status::invalid_argument;
    const Size z = size_of(t, fs);
    if (z.carried == 0) return Status::invalid_argument;
    strings_ = z.ports / 2;
    carried_ = z.carried;
    mics_ = z.mics;
    stride_ = z.carried + z.ports;  // room for the most modes the spring can have
    freq_ = arena.alloc<double>(stride_);
    decay_ = arena.alloc<double>(stride_);
    mass_ = arena.alloc<double>(stride_);
    role_ = arena.alloc<ModeRole>(stride_);
    weight_ = arena.alloc<double>(z.ports * stride_);
    mic_accel_ = arena.alloc<double>(z.mics * stride_);
    mic_vel_ = arena.alloc<double>(z.mics * stride_);
    rest_ = arena.alloc<double>(z.ports * z.ports);
    column_ = arena.alloc<double>(z.ports);
    value_ = arena.alloc<double>(z.ports);
    scratch_ = arena.alloc<double>(z.ports);
    if (arena.failed()) return Status::out_of_memory;
    fs_ = fs;
    const TableArray at = t.find("mic.place_m");
    for (std::size_t j = 0; j < mics_; ++j)
      for (std::size_t i = 0; i < 3; ++i) mic_place_[j][i] = at.number(j, i);
    map_keys(t);
    if (const Status s = carry(t, fs, level_to_hz); s != Status::ok) return s;
    if (const Status s = add_spring(t, fs); s != Status::ok) return s;
    close_ranks();
    ready_ = true;
    return Status::ok;
  }

  /// Arena bytes that init_from() takes.
  template <GivenBoard S>
  [[nodiscard]] static std::size_t required_bytes(const S& s) noexcept {
    const std::size_t n = index(s.modes()), ports = 2 * index(s.strings()), mics = index(s.mics());
    return 3 * Arena::bytes_for<double>(n) + Arena::bytes_for<ModeRole>(n) +
           Arena::bytes_for<double>(ports * n) + 2 * Arena::bytes_for<double>(mics * n) + Arena::kAlign;
  }
  /// The board that s has worked out (the overview's "Another way in"), for its sample rate. report() then
  /// counts its modes as carried. invalid_argument for no modes, no strings or too many microphones;
  /// out_of_memory for a small arena. Whether the numbers are a board's, the bridge asks
  /// (invalid_board_field). O(modes x strings).
  template <GivenBoard S>
  Status init_from(Arena& arena, const S& s) noexcept {
    ready_ = false;
    report_ = {};
    if (s.modes() < 1 || s.strings() < 1 || s.mics() < 0 || s.mics() > kMaxBoardMics)
      return Status::invalid_argument;
    strings_ = index(s.strings()), mics_ = index(s.mics());
    carried_ = stride_ = index(s.modes());
    freq_ = arena.alloc<double>(carried_);
    decay_ = arena.alloc<double>(carried_);
    mass_ = arena.alloc<double>(carried_);
    role_ = arena.alloc<ModeRole>(carried_);
    weight_ = arena.alloc<double>(2 * strings_ * carried_);
    mic_accel_ = arena.alloc<double>(mics_ * carried_);
    mic_vel_ = arena.alloc<double>(mics_ * carried_);
    if (arena.failed()) return Status::out_of_memory;
    fs_ = s.fs();
    for (int k = 0; k < kBoardDescriptionKeys; ++k) {
      first_[k] = s.string_of(kBoardDescriptionLowNote + k, 0);
      count_[k] = 0;
      while (count_[k] < kMaxUnison && s.string_of(kBoardDescriptionLowNote + k, count_[k]) >= 0) ++count_[k];
    }
    for (int n = 0; n < s.modes(); ++n) {
      const ModeGiven m = s.mode(n);
      freq_[index(n)] = m.freq_hz, decay_[index(n)] = m.decay_per_s, mass_[index(n)] = m.mass_kg;
      role_[index(n)] = m.role;
    }
    for (int i = 0; i < 2 * s.strings(); ++i) s.weights(i, &weight_[index(i) * carried_]);
    for (int j = 0; j < s.mics(); ++j) {
      for (std::size_t i = 0; i < 3; ++i) mic_place_[j][i] = s.mic_place_m(j)[i];
      for (int n = 0; n < s.modes(); ++n) {
        mic_accel_[index(j) * carried_ + index(n)] = s.mic_acceleration(j, n);
        mic_vel_[index(j) * carried_ + index(n)] = s.mic_velocity(j, n);
      }
    }
    report_.carried = s.modes();
    ready_ = true;
    return Status::ok;
  }

  /// init() or init_from() has succeeded (and no later one failed).
  [[nodiscard]] bool ready() const noexcept { return ready_; }
  /// The sample rate it was made for [Hz].
  [[nodiscard]] double fs() const noexcept { return fs_; }
  /// Where microphone j of the description stands [m]: x and y from the board's centre in the board's own
  /// directions, z along its normal (three numbers; j < description().mics, unchecked).
  [[nodiscard]] const double* mic_place_m(int j) const noexcept { return mic_place_[j]; }
  /// S, the strings of the table.
  [[nodiscard]] int strings() const noexcept { return static_cast<int>(strings_); }
  /// The string of a key, which is the "segment" of the bridge to attach it to: unison 0 is the one nearest
  /// the bass. -1 for a key outside 21..108 or without such a string.
  [[nodiscard]] int string_of(int note, int unison) const noexcept {
    const int key = note - kBoardDescriptionLowNote;
    if (!ready_ || key < 0 || key >= kBoardDescriptionKeys || unison < 0 || unison >= count_[key]) return -1;
    return first_[key] + unison;
  }
  /// What became of the table.
  [[nodiscard]] const Report& report() const noexcept { return report_; }

  /// The board as a TwoAxisBridge takes it: views into this object and its arena, which must hold until the
  /// bridge has been built. Its weights and its spring belong to fs(), and a bridge at any other rate refuses
  /// it (BoardDescription::fs_hz). Its segments are the strings; note_segment gives each key's first string.
  /// It has no band above the modes (default_high_band refuses it). Empty when not ready().
  [[nodiscard]] BoardDescription description() const noexcept {
    BoardDescription d;
    if (!ready_) return d;
    d.fs_hz = fs_;
    const std::size_t n = carried_ + static_cast<std::size_t>(report_.spring);
    d.modes = static_cast<int>(n);
    d.segments = static_cast<int>(strings_);
    d.freq_hz = freq_.first(n);
    d.decay_per_s = decay_.first(n);
    d.mass_kg = mass_.first(n);
    d.role = role_.first(n);
    d.w_vertical = weight_.first(strings_ * n);
    d.w_horizontal = weight_.subspan(strings_ * n, strings_ * n);
    d.note_segment = std::span<const int>(first_, static_cast<std::size_t>(kBoardDescriptionKeys));
    d.mics = static_cast<int>(mics_);
    d.mic_accel = mic_accel_.first(mics_ * n);
    d.mic_vel = mic_vel_.first(mics_ * n);
    return d;
  }

 private:
  /// The counts that decide the memory: modes below 0.45 fs, ports (2 S), microphones.
  struct Size {
    std::size_t carried = 0, ports = 0, mics = 0;
  };
  /// i as an index.
  static constexpr std::size_t index(int i) noexcept { return static_cast<std::size_t>(i); }
  /// Those of a table that invalid_table_field() takes.
  static Size size_of(const ModeTable& t, double fs) noexcept {
    const TableArray f = t.find("mode.freq_hz");
    Size z;
    while (z.carried < f.rows && f.number(z.carried) < 0.45 * fs) ++z.carried;
    z.ports = 2 * t.find("string.note").rows;
    z.mics = t.find("mic.acceleration").rows;
    return z;
  }

  /// Where each key's strings stand in the table.
  void map_keys(const ModeTable& t) noexcept {
    for (int k = 0; k < kBoardDescriptionKeys; ++k) first_[k] = -1, count_[k] = 0;
    const TableArray note = t.find("string.note");
    for (std::size_t s = 0; s < note.rows; ++s) {
      const int k = note.byte(s) - kBoardDescriptionLowNote;
      if (count_[k]++ == 0) first_[k] = static_cast<int>(s);
    }
  }

  /// Steps 1 and 2: the table's modes below 0.45 fs with their weights for this rate, and into rest_ what the
  /// table gives at rest less what these modes hold of it (R of the overview, its lower triangle).
  Status carry(const ModeTable& t, double fs, double level_to_hz) noexcept {
    const TableArray f = t.find("mode.freq_hz"), d = t.find("mode.decay_per_s"), m = t.find("mode.mass_kg");
    const TableArray r = t.find("mode.role"), w = t.find("port.weight"), c = t.find("port.compliance");
    const TableArray a = t.find("mic.acceleration"), v = t.find("mic.velocity");
    const std::size_t ports = 2 * strings_;
    for (std::size_t p = 0; p < ports; ++p)
      for (std::size_t q = 0; q <= p; ++q) rest_[p * ports + q] = c.number(p, q);
    for (std::size_t n = 0; n < carried_; ++n) {
      decay_[n] = d.number(n);
      const double lost = decay_[n] / (2.0 * std::numbers::pi);
      freq_[n] = std::sqrt((f.number(n) - lost) * (f.number(n) + lost));  // as it swings (step 1)
      mass_[n] = m.number(n);
      const auto given = static_cast<ModeRole>(r.byte(n));
      const bool level = given == ModeRole::plain && freq_[n] <= level_to_hz;
      role_[n] = level ? ModeRole::plain : ModeRole::quasistatic;
      ModeCoeffs k;
      if (const Status s = design_resonant_mode(freq_[n], decay_[n], mass_[n], fs, role_[n], k);
          s != Status::ok)
        return s;
      // The level at resonance: g_n for the ports and the velocity heard, x / sin x for the acceleration. A
      // mode that is exact at rest is so with the table's weights. One that is so only for the strings' sake
      // is heard at its level at resonance all the same: beside a mode at that level the ports leave it short
      // by g_n^2 k.mass / m, k.mass the mass of its design and m its own. A mode that the table itself wants
      // exact at rest is driven and heard far below its resonance, with the table's weights.
      const double x = std::numbers::pi * freq_[n] / fs;
      const double g = std::sqrt(1.0 + 0.25 * k.stiffness / (k.mass * fs * fs));
      double port = 1.0, velocity = 1.0, acceleration = 1.0;
      if (level) {
        port = velocity = g;
        acceleration = x / std::sin(x);
      } else if (given == ModeRole::plain) {
        velocity = g * g * k.mass / mass_[n];
        acceleration = g * k.mass / mass_[n] * (x / std::sin(x));
      }
      for (std::size_t p = 0; p < ports; ++p) weight_[p * stride_ + n] = column_[p] = port * w.number(p, n);
      for (std::size_t j = 0; j < mics_; ++j) {
        mic_accel_[j * stride_ + n] = acceleration * a.number(j, n);
        mic_vel_[j * stride_ + n] = velocity * v.number(j, n);
      }
      // What the mode, as it is stepped, gives at rest: w w^T / stiffness. Mode by mode, so that the inner
      // loop's entries do not wait for each other.
      for (std::size_t p = 0; p < ports; ++p) {
        const double give = -column_[p] / k.stiffness;
        double* const row = rest_.data() + p * ports;
        for (std::size_t q = 0; q <= p; ++q) row[q] = fmadd(give, column_[q], row[q]);
      }
    }
    report_.carried = static_cast<int>(carried_);
    return Status::ok;
  }

  /// Step 3: rest_ taken apart, and a mode for each direction that gives.
  Status add_spring(const ModeTable& t, double fs) noexcept {
    const std::size_t ports = 2 * strings_;
    const TableArray c = t.find("port.compliance");
    double softest = 0.0;
    for (std::size_t p = 0; p < ports; ++p) softest = std::fmax(softest, c.number(p, p));
    const double least = kSpringLeast * softest;
    if (!la::symmetric_eigen(rest_.data(), static_cast<int>(ports), value_.data(), scratch_.data()))
      return Status::unstable;
    // One design for all of them: they differ in their weights only.
    const double hz = kSpringAt * fs;
    const double sigma = 3.0 * std::numbers::ln10 / kSpringT60S;
    ModeCoeffs k;
    if (const Status s = design_resonant_mode(hz, sigma, 1.0, fs, ModeRole::quasistatic, k); s != Status::ok)
      return s;
    report_.least_m_n = value_[0];
    for (double& x : column_) x = 0.0;  // per port, what the refused directions would have taken away [m/N]
    std::size_t n = carried_;
    for (std::size_t i = 0; i < ports; ++i) {
      if (value_[i] < -least) {
        ++report_.refused;
        for (std::size_t p = 0; p < ports; ++p)
          column_[p] = fmadd(-value_[i] * rest_[i * ports + p], rest_[i * ports + p], column_[p]);
      }
      if (!(value_[i] > least)) continue;
      freq_[n] = hz;
      decay_[n] = sigma;
      mass_[n] = 1.0;
      role_[n] = ModeRole::quasistatic;
      // At rest the mode gives weight^2 / stiffness: the direction's share of the spring.
      const double size = std::sqrt(value_[i] * k.stiffness);
      for (std::size_t p = 0; p < ports; ++p) weight_[p * stride_ + n] = size * rest_[i * ports + p];
      ++n;  // the microphones hear nothing of it: their weights stay 0
    }
    report_.spring = static_cast<int>(n - carried_);
    for (std::size_t p = 0; p < ports; ++p)
      if (column_[p] > 0.0)
        report_.static_error = std::fmax(report_.static_error, column_[p] / c.number(p, p));
    return report_.static_error <= kMostStaticError ? Status::ok : Status::invalid_argument;
  }

  /// The rows of the weights moved together: they were laid out for as many modes as the spring could have,
  /// and a BoardDescription has them one right after the other.
  void close_ranks() noexcept {
    const std::size_t n = carried_ + static_cast<std::size_t>(report_.spring);
    const auto close = [&](std::span<double> a, std::size_t rows) noexcept {
      for (std::size_t r = 1; r < rows; ++r)
        for (std::size_t i = 0; i < n; ++i) a[r * n + i] = a[r * stride_ + i];
    };
    close(weight_, 2 * strings_);
    close(mic_accel_, mics_);
    close(mic_vel_, mics_);
  }

  std::span<double> freq_, decay_, mass_;  ///< per mode: [Hz], [1/s], [kg]; carried modes, then the spring's
  std::span<ModeRole> role_;               ///< per mode
  std::span<double> weight_;               ///< [2 S][modes]: the strings' vertical rows, then those across
  std::span<double> mic_accel_, mic_vel_;  ///< [mics][modes] [Pa s^2/m], [Pa s/m]
  std::span<double> rest_;                 ///< [2 S][2 S]: R [m/N], and then its directions as rows
  std::span<double> column_, value_, scratch_;  ///< 2 S each: a mode's weights; the l_k; the solver's own
  std::size_t strings_ = 0, carried_ = 0, mics_ = 0;  ///< S, the table's modes carried, microphones
  std::size_t stride_ = 0;                            ///< modes that every row has room for
  int first_[kBoardDescriptionKeys] = {};             ///< each key's first string, or -1
  int count_[kBoardDescriptionKeys] = {};             ///< how many strings it has
  double fs_ = 0.0;                                   ///< the sample rate [Hz]
  double mic_place_[kMaxBoardMics][3] = {};           ///< the microphones' places [m]
  Report report_;                                     ///< what became of the table
  bool ready_ = false;                                ///< the last init() succeeded
};

}  // namespace bdsm
