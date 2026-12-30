// -- Assemblies / LoopSources: every string built from its row, every hammer from its spec ------------------
// OBJECT:    the bodies of LoopSources.
// INVARIANT: that of loop_sources.hpp: what piano.hpp does for the engine's clusters is done here with
//            the same numbers in the same order. required_bytes() and init() walk through the same
//            strings.
// ENFORCED:  test: test_full_piano.cpp.
// SEE:       loop_sources.hpp (read it first); piano.hpp, build_string() and add_contacts().

#include "bdsm/assemblies/loop_sources.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <limits>
#include <numeric>
#include <span>

#include "bdsm/assemblies/board_frame.hpp"

namespace bdsm {

namespace {

/// An index, as the containers want it.
constexpr std::size_t at(int i) noexcept { return static_cast<std::size_t>(i); }

/// The ports of key `ks`'s strings: its hammer's, and what else `piano` has on them.
PianoStringPorts ports_of(const PianoSpec& piano, const StringKeySpec& ks) noexcept {
  return PianoStringPorts::of(piano.pickups, ks.damper.ports());
}

// ===========================================================================================================
// What a microphone hears of the board's spring
// ===========================================================================================================

/// The most rows that a table may have: three directions.
constexpr std::size_t kMostRows = at(3 * LoopTable::kUnison * LoopTable::kKeys);
/// A number for each row of a board.
using Rows = std::array<double, kMostRows>;

/// How the rows give way when each is pushed by x: out = M x with M = S L S' + D [1/kg]. L is the spring
/// as the points have it, S a row's weights there, and D what each key's pins give way by themselves.
void give_way(const LoopTable& board, const Rows& x, Rows& out) noexcept {
  const LoopArrays& a = board.arrays();
  const std::size_t points = at(board.counts().points), reads = at(LoopTable::kReads);
  std::array<double, at(LoopTable::kMostPoints)> pushed{}, moved{};
  for (std::size_t r = 0; r < a.point.rows; ++r)
    for (std::size_t i = 0; i < reads; ++i)
      pushed[a.point.byte(r * reads + i)] += a.point_weight.number(r, i) * x[r];
  for (std::size_t p = 0; p < points; ++p)
    for (std::size_t q = 0; q < points; ++q) moved[p] += a.spring_points.number(p, q) * pushed[q];
  for (std::size_t r = 0; r < a.point.rows; ++r) {
    out[r] = 0.0;
    for (std::size_t i = 0; i < reads; ++i)
      out[r] += a.point_weight.number(r, i) * moved[a.point.byte(r * reads + i)];
    const int s = static_cast<int>(r) % board.counts().strings;
    const std::size_t first = r - at(board.unison(s)), strings = at(board.strings_of(board.note(s)));
    for (std::size_t u = 0; u < strings; ++u) out[r] += a.own_spring.number(r, u) * x[first + u];
  }
}

/// How loud the spring can be at a microphone that hears the mode of 1 kg under row r by h_r: the square
/// of the largest h' v among all speeds v with v' M v = 1, whose energy is half a joule. That is h' M^-1
/// h. Found by conjugate gradients, which need no matrix, and some hundred steps for a grand (the rows
/// give way 400 times as much in one pattern as in another). Infinite if something is heard that does not
/// move.
double heard_of_spring(const LoopTable& board, const Rows& h) noexcept {
  const auto product = [](const Rows& x, const Rows& y) {
    return std::inner_product(x.begin(), x.end(), y.begin(), 0.0);
  };
  Rows left = h, toward = h, gives{};
  double size = product(h, h), sum = 0.0;
  const double enough = 1e-18 * size;  // then the sum is right to twelve digits and more
  for (std::size_t step = 0; step < 2 * kMostRows && size > enough; ++step) {
    give_way(board, toward, gives);
    const double curved = product(toward, gives);
    if (!(curved > 0.0)) return std::numeric_limits<double>::infinity();
    const double far = size / curved, before = size;
    sum += far * size;
    for (std::size_t r = 0; r < kMostRows; ++r) left[r] -= far * gives[r];
    size = product(left, left);
    for (std::size_t r = 0; r < kMostRows; ++r) toward[r] = left[r] + size / before * toward[r];
  }
  return size > enough ? std::numeric_limits<double>::infinity() : sum;
}

}  // namespace

/// Declared in the header. Both sides go key by key from the bass and a key's strings from the lowest on,
/// so equal numbers mean the same strings.
bool LoopSources::fits(const PianoSpec& piano, const LoopTable& board) noexcept {
  if (board.rate_hz() != piano.fs) return false;
  for (int k = 0; k < kKeys; ++k) {
    const int here = piano.keys[k].present ? piano.keys[k].key.unison : 0;
    if (board.strings_of(PianoSpec::kLowestNote + k) != here) return false;
  }
  return true;
}

/// Declared in the header; the overview has the reasons. A mode of 1 kg with the speeds v before and v'
/// after a sample is heard as A (v' - v) / T + R (v' + v) / 2, and so are the spring's modes, one under
/// each row. What stands at v' and what stands at v make a sum of squares each.
double LoopSources::silent_energy(const PianoSpec& piano, const LoopTable& board, double louder) noexcept {
  const double hears = piano.mic_gain_per_pa * louder;  // [full scale / Pa]
  if (!(hears > 0.0)) return 0.0;
  const LoopArrays& a = board.arrays();
  double loudest = 0.0;  // a, at the place where it is largest [Pa / sqrt(J)]
  for (std::size_t m = 0; m < at(board.counts().mics); ++m) {
    double both = 0.0;
    for (const double side : {1.0, -1.0}) {
      double squares = 0.0;
      for (std::size_t n = 0; n < at(board.counts().modes); ++n) {
        const double h =
            a.mic_acceleration.number(m, n) * piano.fs + side * 0.5 * a.mic_velocity.number(m, n);
        squares += h * h;
      }
      Rows of_rows{};
      for (std::size_t r = 0; r < at(board.counts().rows()); ++r)
        of_rows[r] =
            a.mic_row_acceleration.number(m, r) * piano.fs + side * 0.5 * a.mic_row_velocity.number(m, r);
      both += std::sqrt(2.0 * (squares + heard_of_spring(board, of_rows)));
    }
    loudest = std::fmax(loudest, both);
  }
  if (!(loudest > 0.0)) return 0.0;
  const double silence_pa = std::pow(10.0, piano.sleep_bound_dbfs / 20.0) / hears;
  const double root = silence_pa / (2.0 * loudest);
  return root * root;
}

/// Declared in the header.
int LoopSources::alongs(const StringKeySpec& key, int k) noexcept {
  return PianoSpec::kLowestNote + k <= kEachToNote ? key.unison : 1;
}

/// Declared in the header. Tuned by its tension, a string has the same steel and weight as before: nothing of
/// this depends on it.
StringAlong LoopSources::along_of(const StringKeySpec& key, int k, int n, int& row) noexcept {
  const bool each = PianoSpec::kLowestNote + k <= kEachToNote;
  row = each ? n : key.unison / 2;
  return string_along(StringKey<double>::tuned(key, row), each ? 1 : key.unison);
}

/// Declared in the header.
std::size_t LoopSources::required_bytes(const PianoSpec& piano, const PianoStringTable& table,
                                        bool along) noexcept {
  std::size_t keys = 0, strings = 0, bytes = 0;
  for (int k = 0; k < kKeys; ++k) {
    const PianoKeySpec& key = piano.keys[k];
    if (!key.present) continue;
    ++keys;
    for (int i = 0; i < key.key.unison; ++i)
      for (int axis = 0; axis < kAxes; ++axis, ++strings)
        bytes += CBString<double>::required_bytes(piano_bank_modes(table.at(k, i, axis), piano.fs),
                                                  ports_of(piano, key.key).count);
    for (int n = 0, row = 0; along && n < alongs(key.key, k); ++n, ++strings)
      bytes += CBString<double>::required_bytes(along_modes(along_of(key.key, k, n, row), kAlongTopHz), 0);
  }
  return bytes + Arena::bytes_for<LoopKeySource>(keys) + Arena::bytes_for<CBString<double>>(strings);
}

/// Declared in the header.
Status LoopSources::init(Arena& arena, const PianoSpec& piano, const PianoStringTable& table, bool along,
                         bool metal) noexcept {
  keys_ = {};
  if (invalid_field(piano) != nullptr || (metal && !along)) return Status::invalid_argument;
  std::size_t keys = 0, strings = 0;
  for (int k = 0; k < kKeys; ++k) {
    const StringKeySpec& key = piano.keys[k].key;
    if (piano.keys[k].present) ++keys, strings += at(kAxes * key.unison + (along ? alongs(key, k) : 0));
  }
  if (keys == 0) return Status::invalid_argument;
  const std::span<LoopKeySource> source = arena.alloc<LoopKeySource>(keys);
  const std::span<CBString<double>> string = arena.alloc<CBString<double>>(strings);
  if (arena.failed()) return Status::out_of_memory;

  std::size_t n = 0, s = 0;
  for (int k = 0; k < kKeys; ++k) {
    const StringKeySpec& ks = piano.keys[k].key;
    if (!piano.keys[k].present) continue;
    LoopKeySource& to = source[n];
    key_[n++] = k;
    to.unisons = ks.unison;
    to.steps = std::max(ks.substeps, 1);
    to.hammer = hammer_of(piano, k);
    const PianoStringPorts ports = ports_of(piano, ks);
    for (int i = 0; i < ks.unison; ++i) {
      for (int axis = 0; axis < kAxes; ++axis, ++s) {
        const PianoString& row = table.at(k, i, axis);
        if (invalid_field(row) != nullptr) return Status::invalid_argument;
        if (const Status st =
                string[s].init(arena, piano_bank_modes(row, piano.fs), ports.count, to.steps * piano.fs);
            st != Status::ok)
          return st;
        if (const Status st =
                configure_piano_string(string[s], row, ports, piano.fs, ks.damper.compensate_warping);
            st != Status::ok)
          return st;
        to.string[at(i)].direction[at(axis)] = &string[s];
      }
      // Its damper presses on both directions alike: PairBody refuses strings of which that is not so.
      to.string[at(i)].damper = ports.damper >= 0 ? string[s - 1].dashpot() : 0.0;
    }
    // Along themselves they go at the host's rate, whatever the key's hammer needs.
    for (int i = 0, row = 0; along && i < alongs(ks, k); ++i, ++s) {
      const StringAlong own = along_of(ks, k, i, row);
      if (const Status st = string[s].init(arena, along_modes(own, kAlongTopHz), 0, piano.fs);
          st != Status::ok)
        return st;
      if (const Status st = configure_string_along(string[s], own, kAlongTopHz); st != Status::ok) return st;
      to.string[at(row)].along = &string[s];
    }
    for (int i = 0; metal && PianoSpec::kLowestNote + k <= kMetalToNote && i < ks.unison; ++i) {
      const StringPhysics physics = StringKey<double>::tuned(ks, i);
      const StringAlong own = string_along(physics);
      to.string[at(i)].stretch_n = own.hold_n - physics.tension_n;
      to.string[at(i)].tension_n = physics.tension_n;
      to.string[at(i)].length_m = own.length_m;
    }
  }
  keys_ = source;
  return Status::ok;
}

/// Declared in the header; the overview has the gaps and the shares.
LoopHammerSource LoopSources::hammer_of(const PianoSpec& piano, int k) noexcept {
  const PianoKeySpec& key = piano.keys[k];
  const HammerSpec& spec = key.key.hammer;
  HammerSpec soft = spec;
  soft.felt_force_1mm_n *= piano.una_corda_felt_scale;
  const HammerPush push = hammer_push(spec.horizontal_fraction);
  LoopHammerSource hammer{.port = 0,  // PianoStringPorts: the hammer's is always the first
                          .y0 = 1.0 / (piano.fs * std::max(key.key.substeps, 1) * spec.mass_kg),
                          .felt = spec.felt_law(),
                          .soft = soft.felt_law(),
                          .catch_m = spec.catch_distance_m};
  for (int i = 0; i < kLoopUnison; ++i) hammer.gap_m[at(i)] = -spec.catch_distance_m - key.hammer_gap_m[i];
  hammer.share.fill({-push.vertical, -push.horizontal});
  return hammer;
}

}  // namespace bdsm
