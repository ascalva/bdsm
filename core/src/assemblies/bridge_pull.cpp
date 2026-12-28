// -- Assemblies / Bridge pull (implementation): the board's give under each key, and the strings set by it --
// OBJECT:    bridge_pull.hpp's functions, over two views of a board: what they need of a live one and of a
//            full one is the same, each mode's step and how much it moves the strings of a key.
// INVARIANT: every key's pull is known before the first string is touched, and nothing is refused after that,
//            so a refusal has changed nothing; the board is only read.
// ENFORCED:  test: test_bridge_pull.cpp (bridge_pull.hpp says what for).
// SEE:       bridge_pull.hpp (the formula and what its letters mean).

#include "bdsm/assemblies/bridge_pull.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <numbers>
#include <span>

#include "bdsm/assemblies/piano_tuning.hpp"
#include "bdsm/fp.hpp"
#include "bdsm/resonators/mode_design.hpp"
#include "bdsm/resonators/string_modes.hpp"
#include "bdsm/rt/arena.hpp"

namespace bdsm {
namespace {

constexpr int kKeys = PianoSpec::kKeys;

/// i as an index.
constexpr std::size_t at(int i) noexcept { return static_cast<std::size_t>(i); }

// ===========================================================================================================
// A board, as the pull needs it
// ===========================================================================================================

/// A live board: the modes below its split, then those of the key itself.
class LiveView {
 public:
  /// Of this one, for as long as it is there.
  explicit LiveView(const LiveBoard& board) noexcept : board_(board) {}
  /// It has been made.
  [[nodiscard]] bool ready() const noexcept { return board_.ready(); }
  /// The sample rate it has been made for [Hz].
  [[nodiscard]] double fs() const noexcept { return board_.fs(); }
  /// How many modes move the strings of a key.
  [[nodiscard]] int modes() const noexcept { return board_.modes() + board_.own_modes(); }
  /// Their steps, modes() of them.
  Status steps(std::span<ModeCoeffs> step) const noexcept {
    for (int n = 0; n < board_.modes(); ++n) step[at(n)] = board_.mode(n);
    for (int m = 0; m < board_.own_modes(); ++m) step[at(board_.modes() + m)] = board_.own_mode(m);
    return Status::ok;
  }
  /// The place of a key's string: its end up and down, or -1.
  [[nodiscard]] int place(int note, int unison) const noexcept { return board_.string_of(note, unison); }
  /// The speed there for a unit speed of each mode, into w.
  void speeds(int place, std::span<double> w) const noexcept {
    board_.speeds_of_end(place, w.data());
    for (int m = 0; m < board_.own_modes(); ++m) w[at(board_.modes() + m)] = board_.own_weight(place, m);
  }

 private:
  const LiveBoard& board_;
};

/// A full board: its modes and the ones that stand for its spring, as a bridge is given them.
class FullView {
 public:
  /// Of this one, for as long as it is there.
  explicit FullView(const FullBoard& board) noexcept : board_(board), of_(board.description()) {}
  /// It has been made.
  [[nodiscard]] bool ready() const noexcept { return board_.ready(); }
  /// The sample rate it has been made for [Hz].
  [[nodiscard]] double fs() const noexcept { return board_.fs(); }
  /// How many modes move the strings of a key.
  [[nodiscard]] int modes() const noexcept { return of_.modes; }
  /// Their steps, modes() of them, as the bridge's bank makes them. The status is mode_design.hpp's.
  Status steps(std::span<ModeCoeffs> step) const noexcept {
    for (std::size_t n = 0; n < step.size(); ++n)
      if (const Status s = design_resonant_mode(of_.freq_hz[n], of_.decay_per_s[n], of_.mass_kg[n],
                                                board_.fs(), of_.role[n], step[n]);
          s != Status::ok)
        return s;
    return Status::ok;
  }
  /// The place of a key's string: its port up and down, or -1.
  [[nodiscard]] int place(int note, int unison) const noexcept { return board_.string_of(note, unison); }
  /// The speed there for a unit speed of each mode, into w.
  void speeds(int place, std::span<double> w) const noexcept {
    const std::span<const double> row = of_.w_vertical.subspan(at(place) * w.size(), w.size());
    std::copy(row.begin(), row.end(), w.begin());
  }

 private:
  const FullBoard& board_;
  BoardDescription of_;  ///< views into the board
};

// ===========================================================================================================
// One key
// ===========================================================================================================

/// The board under one key.
struct Ground {
  std::span<const ModeCoeffs> step;  ///< each mode's step ...
  /// ... and N times the square of how much it moves the strings on the mean: then the sum over the modes is
  /// the way that each of the N strings goes on the mean, when all of them push alike.
  std::span<const double> share;
  double fs = 0.0;  ///< the sample rate [Hz]
};

/// How far the bridge gives way in step with a push of 1 N at hz [m/N]: Im Y / w, over all modes.
double give(const Ground& ground, double hz) noexcept {
  const UnitCirclePoint z = unit_circle_point(ground.fs, hz);
  double im = 0.0;
  for (std::size_t n = 0; n < ground.step.size(); ++n)
    im = fmadd(ground.share[n], discrete_mobility(ground.step[n], ground.fs, z).im, im);
  return im / (2.0 * std::numbers::pi * hz);
}

/// By how much the bridge pulls this string's key [cent]: each partial's pull, and their mean by weight, no
/// more than kMostCents. NaN for a string that has no first partial.
double pull_of(const StringPhysics& string, const Ground& ground) noexcept {
  double sum = 0.0, weights = 0.0;
  for (int n = 1; n <= BridgePull::kPartials; ++n) {
    const StringPartial partial = string_partial(string, n);
    if (n > 1 && !(partial.freq_hz < BridgePull::kHighestHz)) break;  // a NaN, too: it has no more partials
    const double omega = 2.0 * std::numbers::pi * partial.freq_hz;
    const double hold = partial.boundary_kg * omega;
    const double pushes = hold * hold / (2.0 * partial.mass_kg);  // k_n
    const double cents = -1200.0 / std::numbers::ln2 * pushes * give(ground, partial.freq_hz);
    const double weight = pitch_weight(n, partial.freq_hz);
    sum += weight * cents, weights += weight;
  }
  const double cents = sum / weights;
  if (!std::isfinite(cents)) return std::numeric_limits<double>::quiet_NaN();
  return std::clamp(cents, -BridgePull::kMostCents, BridgePull::kMostCents);
}

/// The one string that stands for a key's: its first, at the pitch around which they lie.
StringPhysics middle_string(const StringKeySpec& key) noexcept {
  double sum = 0.0;
  for (int j = 0; j < key.unison; ++j) sum += key.detune_cents[j];
  return string_detuned(key.strings[0], sum / key.unison);
}

// ===========================================================================================================
// All keys
// ===========================================================================================================

/// The pull of every key, its strings moved `rounds` times by what was found before.
template <class View>
Status find_pulls(const PianoSpec& spec, const View& board, int rounds, BridgePull& pull) noexcept {
  if (!board.ready()) return Status::not_ready;
  if (spec.fs != board.fs()) return Status::invalid_argument;
  const std::size_t modes = at(board.modes());
  HeapArena room(Arena::bytes_for<ModeCoeffs>(modes) + 2 * Arena::bytes_for<double>(modes));
  const std::span<ModeCoeffs> step = room.alloc<ModeCoeffs>(modes);
  const std::span<double> speed = room.alloc<double>(modes), share = room.alloc<double>(modes);
  if (step.size() != modes || speed.size() != modes || share.size() != modes) return Status::out_of_memory;
  if (const Status s = board.steps(step); s != Status::ok) return s;

  BridgePull found;
  for (int k = 0; k < kKeys; ++k) {
    if (!spec.keys[k].present) continue;
    const StringKeySpec& key = spec.keys[k].key;
    if (key.unison < 1 || key.unison > StringKeySpec::kMaxUnison) return Status::invalid_argument;
    // The strings' mean speed in each mode, first added up in `share`.
    std::fill(share.begin(), share.end(), 0.0);
    for (int j = 0; j < key.unison; ++j) {
      const int place = board.place(PianoSpec::kLowestNote + k, j);
      if (place < 0) return Status::invalid_argument;
      board.speeds(place, speed);
      for (std::size_t n = 0; n < modes; ++n) share[n] += speed[n] / key.unison;
    }
    for (double& w : share) w *= key.unison * w;

    const Ground ground{step, share, spec.fs};
    const StringPhysics string = middle_string(key);
    double cents = pull_of(string, ground);
    if (!std::isfinite(cents)) return Status::invalid_argument;  // the string as it is has no pitch
    // From here on a NaN says that the string has no pitch where it would have to go. It passes through every
    // further round, and tune_on() then finds that the key cannot sound there.
    for (int i = 0; i < rounds; ++i) cents = pull_of(string_detuned(string, -cents), ground);
    found.cents[k] = cents;
  }
  pull = found;
  return Status::ok;
}

/// The pulls, and then the pins. A key whose strings cannot follow keeps the pitch that they have.
template <class View>
Status tune_on(PianoSpec& spec, const View& board, BridgePull& pull) noexcept {
  BridgePull found;
  if (const Status s = find_pulls(spec, board, BridgePull::kRounds, found); s != Status::ok) return s;
  for (int k = 0; k < kKeys; ++k) {
    if (!spec.keys[k].present || found.cents[k] == 0.0) continue;
    StringKeySpec key = spec.keys[k].key;
    for (StringPhysics& string : key.strings) string = string_detuned(string, -found.cents[k]);
    if (key_can_sound(key, spec.fs))
      spec.keys[k].key = key;
    else
      found.cents[k] = 0.0;
  }
  pull = found;
  return Status::ok;
}

}  // namespace

// ===========================================================================================================
// The functions of the header
// ===========================================================================================================

/// A bell over the pitches around 600 Hz, 0.8 of an octave wide, times 1 / n and the strike's |sin(n pi /
/// 8)|.
double pitch_weight(int n, double freq_hz) noexcept {
  const double octaves = std::log2(freq_hz / 600.0) / 0.8;
  return std::fabs(std::sin(n * std::numbers::pi / 8.0)) * std::exp(-0.5 * octaves * octaves) / n;
}

/// The strings as they are: no round.
Status bridge_pull(const PianoSpec& spec, const LiveBoard& board, BridgePull& pull) noexcept {
  return find_pulls(spec, LiveView(board), 0, pull);
}

/// As on the live board.
Status bridge_pull(const PianoSpec& spec, const FullBoard& board, BridgePull& pull) noexcept {
  return find_pulls(spec, FullView(board), 0, pull);
}

/// The live board's own places.
Status tune_on_board(PianoSpec& spec, const LiveBoard& board, BridgePull& pull) noexcept {
  return tune_on(spec, LiveView(board), pull);
}

/// The full board's.
Status tune_on_board(PianoSpec& spec, const FullBoard& board, BridgePull& pull) noexcept {
  return tune_on(spec, FullView(board), pull);
}

}  // namespace bdsm
