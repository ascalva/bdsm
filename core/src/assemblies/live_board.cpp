// -- Assemblies / LiveBoard: the reading of its table, and the give modes
// ------------------------------------ OBJECT:    LiveBoard's plan-time work: what a table must hold, how
// much memory a board takes, and init():
//            the modes' steps and levels at the sample rate, and for each key and direction the two modes
//            that carry what is missing at rest.
// INVARIANT: invalid_table_field() reads nothing beyond an array that it has not measured yet, and init()
//            only a table that it has passed; a give mode's spring is never negative.
// ENFORCED:  test: test_live_board.cpp (every array missing, short, or with one bad number; the give at
//            rest of keys with one, two and three strings against a board worked out by hand).
// SEE:       live_board.hpp (the overview: the formulas and the names); full_board.hpp (the same work for
//            the full board).

#include "bdsm/assemblies/live_board.hpp"

namespace bdsm {

// ===========================================================================================================
// The table
// ===========================================================================================================

const char* LiveBoard::invalid_table_field(const ModeTable& t) noexcept {
  // 1. The modes below the split.
  const TableArray to = t.find("mode.complete_to_hz");
  if (!to.is(1, 1) || !(to.number(0) > 0.0)) return "mode.complete_to_hz";
  const TableArray f = t.find("mode.freq_hz"), d = t.find("mode.decay_per_s");
  const std::size_t n = f.rows;
  if (n < 1 || !f.is(n, 1)) return "mode.freq_hz";
  if (!d.is(n, 1) || !swings(f, d, n)) return "mode.decay_per_s";
  const TableArray m = t.find("mode.mass_kg"), r = t.find("mode.role");
  if (!m.is(n, 1)) return "mode.mass_kg";
  if (!r.is_bytes(n)) return "mode.role";
  for (std::size_t i = 0; i < n; ++i) {
    if (i > 0 && f.number(i) < f.number(i - 1)) return "mode.freq_hz";
    if (!(m.number(i) > 0.0) || !std::isfinite(m.number(i))) return "mode.mass_kg";
    if (!valid(static_cast<ModeRole>(r.byte(i)))) return "mode.role";
  }
  // 2. The strings, key by key from the bass.
  const TableArray note = t.find("string.note"), unison = t.find("string.unison");
  const std::size_t s = note.rows;
  if (s < 1 || !note.is_bytes(s)) return "string.note";
  if (!unison.is_bytes(s)) return "string.unison";
  for (std::size_t i = 0; i < s; ++i) {
    const int key = note.byte(i) - kBoardDescriptionLowNote;
    if (key < 0 || key >= kKeys || (i > 0 && note.byte(i) < note.byte(i - 1))) return "string.note";
    const bool same_key = i > 0 && note.byte(i) == note.byte(i - 1);
    if (unison.byte(i) != (same_key ? unison.byte(i - 1) + 1 : 0) || unison.byte(i) >= kMaxUnison)
      return "string.unison";
  }
  // 3. The points, and who reads what. The table numbers them in bytes.
  const TableArray arc = t.find("point.arc_m");
  const std::size_t p = arc.rows;
  if (p < 1 || p > 256 || !arc.is(p, 1)) return "point.arc_m";
  if (!reads_ok(t.find("string.point"), t.find("string.point_weight"), kDirections * s, p))
    return "string.point";
  const TableArray first = t.find("band.first_mode");
  const std::size_t bands = first.rows < 2 ? 0 : first.rows - 1;
  if (bands < 1 || bands > static_cast<std::size_t>(kMostBands) || !first.is(bands + 1, 1))
    return "band.first_mode";
  if (first.number(0) != 0.0 || first.number(bands) != static_cast<double>(n)) return "band.first_mode";
  for (std::size_t b = 0; b < bands; ++b) {
    const double begin = first.number(b), end = first.number(b + 1);
    if (!(end > begin) || end != std::floor(end)) return "band.first_mode";
    const int k = static_cast<int>(b);
    const TableArray g = t.find(Name(k, "weight").view());
    if (g.cols < 1 || g.cols > 256 || !g.is(static_cast<std::size_t>(end - begin), g.cols) || !finite(g))
      return "band<b>.weight";
    if (!reads_ok(t.find(Name(k, "point_node").view()), t.find(Name(k, "point_node_weight").view()), p,
                  g.cols))
      return "band<b>.point_node";
  }
  // 4. The keys' own modes, and what gives way at rest.
  const TableArray of = t.find("own.freq_hz"), od = t.find("own.decay_per_s"), ow = t.find("own.weight");
  const std::size_t slices = of.rows;
  if (slices < 1 || !of.is(slices, 1)) return "own.freq_hz";
  if (!od.is(slices, 1) || !swings(of, od, slices)) return "own.decay_per_s";
  if (!ow.is(kDirections * s, slices) || !finite(ow)) return "own.weight";
  const TableArray give = t.find("key.give_above");
  if (!give.is(static_cast<std::size_t>(kDirections * kKeys), kMaxUnison * kMaxUnison) || !finite(give))
    return "key.give_above";
  // 5. The microphones.
  const TableArray a = t.find("mic.acceleration"), v = t.find("mic.velocity");
  const TableArray o = t.find("own.mic_acceleration");
  if (a.rows > static_cast<std::size_t>(kMaxBoardMics) || !a.is(a.rows, n) || !finite(a))
    return "mic.acceleration";
  if (!v.is(a.rows, n) || !finite(v)) return "mic.velocity";
  if (!o.is(a.rows * static_cast<std::size_t>(kDirections * kKeys), slices) || !finite(o))
    return "own.mic_acceleration";
  return nullptr;
}

std::size_t LiveBoard::required_bytes(const ModeTable& t) noexcept {
  if (invalid_table_field(t) != nullptr) return 0;
  const std::size_t n = t.find("mode.freq_hz").rows, bands = t.find("band.first_mode").rows - 1;
  const std::size_t rows = kDirections * t.find("string.note").rows, mics = t.find("mic.acceleration").rows;
  const std::size_t own = t.find("own.freq_hz").rows + kGiveModes;
  std::size_t nodes = 0;
  for (std::size_t b = 0; b < bands; ++b) {
    const TableArray g = t.find(Name(static_cast<int>(b), "weight").view());
    nodes += g.size();
  }
  return Arena::bytes_for<ModeCoeffs>(n) + Arena::bytes_for<double>(n) + Arena::bytes_for<Band>(bands) +
         Arena::bytes_for<double>(nodes) + Arena::bytes_for<ReadsFour>(bands * t.find("point.arc_m").rows) +
         Arena::bytes_for<ReadsFour>(rows) + Arena::bytes_for<ModeCoeffs>(own) +
         Arena::bytes_for<double>(rows * own) +
         Arena::bytes_for<double>(mics * static_cast<std::size_t>(kDirections * kKeys) * own) +
         2 * Arena::bytes_for<double>(mics * n) +
         Arena::bytes_for<double>(static_cast<std::size_t>(kMaxUnison) * n) + Arena::kAlign;
}

// ===========================================================================================================
// The board at one rate
// ===========================================================================================================

Status LiveBoard::init(Arena& arena, const ModeTable& t, double fs) noexcept {
  ready_ = false;
  if (invalid_table_field(t) != nullptr || !std::isfinite(fs) || !(fs >= least_fs_hz(t)))
    return Status::invalid_argument;
  // 1. The memory.
  const std::size_t n = t.find("mode.freq_hz").rows, bands = t.find("band.first_mode").rows - 1;
  const std::size_t own = t.find("own.freq_hz").rows + kGiveModes;
  points_ = static_cast<int>(t.find("point.arc_m").rows);
  strings_ = static_cast<int>(t.find("string.note").rows);
  mics_ = static_cast<int>(t.find("mic.acceleration").rows);
  fs_ = fs;
  const std::size_t rows = kDirections * at(strings_);
  mode_ = arena.alloc<ModeCoeffs>(n);
  more_ = arena.alloc<double>(n);
  band_ = arena.alloc<Band>(bands);
  if (arena.failed()) return Status::out_of_memory;
  const TableArray first = t.find("band.first_mode");
  std::size_t nodes = 0;
  for (std::size_t b = 0; b < bands; ++b) {
    Band& x = band_[b];
    x.first = static_cast<int>(first.number(b));
    x.modes = static_cast<int>(first.number(b + 1)) - x.first;
    x.nodes = static_cast<int>(t.find(Name(static_cast<int>(b), "weight").view()).cols);
    x.start = nodes;
    nodes += at(x.modes) * at(x.nodes);
  }
  node_weight_ = arena.alloc<double>(nodes);
  point_reads_ = arena.alloc<ReadsFour>(bands * at(points_));
  string_reads_ = arena.alloc<ReadsFour>(rows);
  own_ = arena.alloc<ModeCoeffs>(own);
  own_weight_ = arena.alloc<double>(rows * own);
  own_mic_ = arena.alloc<double>(at(mics_) * at(kDirections * kKeys) * own);
  mic_accel_ = arena.alloc<double>(at(mics_) * n);
  mic_vel_ = arena.alloc<double>(at(mics_) * n);
  scratch_ = arena.alloc<double>(at(kMaxUnison) * n);
  if (arena.failed()) return Status::out_of_memory;
  // 2. Which string is whose, and who reads what.
  for (int k = 0; k < kKeys; ++k) first_[k] = -1, count_[k] = 0;
  const TableArray note = t.find("string.note");
  for (std::size_t s = 0; s < note.rows; ++s) {
    const int k = note.byte(s) - kBoardDescriptionLowNote;
    if (count_[k]++ == 0) first_[k] = static_cast<int>(s);
  }
  take(t.find("string.point"), t.find("string.point_weight"), string_reads_);
  for (std::size_t b = 0; b < bands; ++b) {
    const int k = static_cast<int>(b);
    take(t.find(Name(k, "point_node").view()), t.find(Name(k, "point_node_weight").view()),
         point_reads_.subspan(b * at(points_), at(points_)));
  }
  // 3. The modes, and what is missing at rest.
  if (const Status s = take_modes(t); s != Status::ok) return s;
  if (const Status s = take_own(t); s != Status::ok) return s;
  if (const Status s = add_give(t); s != Status::ok) return s;
  ready_ = true;
  return Status::ok;
}

/// The modes below the split: their steps, their weights at their level, and what each gives too much at
/// rest for a (levelled) weight of 1.
Status LiveBoard::take_modes(const ModeTable& t) noexcept {
  const TableArray f = t.find("mode.freq_hz"), d = t.find("mode.decay_per_s"), m = t.find("mode.mass_kg");
  const TableArray r = t.find("mode.role"), a = t.find("mic.acceleration"), v = t.find("mic.velocity");
  const std::size_t modes = mode_.size();
  for (std::size_t b = 0; b < band_.size(); ++b) {
    const Band& x = band_[b];
    const TableArray g = t.find(Name(static_cast<int>(b), "weight").view());
    for (int i = 0; i < x.modes; ++i) {
      const std::size_t n = at(x.first + i);
      ModeCoeffs& c = mode_[n];
      Level level;
      if (const Status s =
              step_of(f.number(n), d.number(n), m.number(n), fs_, static_cast<ModeRole>(r.byte(n)), c, level);
          s != Status::ok)
        return s;
      const double omega = 2.0 * std::numbers::pi * f.number(n);
      more_[n] = 1.0 / c.stiffness - 1.0 / (level.port * level.port * m.number(n) * omega * omega);
      double* const out = &node_weight_[x.start + at(i) * at(x.nodes)];
      for (std::size_t k = 0; k < at(x.nodes); ++k) out[k] = level.port * g.number(at(i), k);
      for (std::size_t j = 0; j < at(mics_); ++j) {
        mic_accel_[j * modes + n] = level.acceleration * a.number(j, n);
        mic_vel_[j * modes + n] = level.port * v.number(j, n);
      }
    }
  }
  return Status::ok;
}

/// The keys' broad modes, and the step of the give modes, whose weights add_give() finds.
Status LiveBoard::take_own(const ModeTable& t) noexcept {
  const TableArray f = t.find("own.freq_hz"), d = t.find("own.decay_per_s"), w = t.find("own.weight");
  const TableArray a = t.find("own.mic_acceleration");
  const std::size_t own = own_.size(), broad = own - kGiveModes, rows = kDirections * at(strings_);
  for (double& x : own_weight_) x = 0.0;
  for (double& x : own_mic_) x = 0.0;
  for (std::size_t m = 0; m < broad; ++m) {
    Level level;
    if (const Status s = step_of(f.number(m), d.number(m), 1.0, fs_, ModeRole::plain, own_[m], level);
        s != Status::ok)
      return s;
    for (std::size_t i = 0; i < rows; ++i) own_weight_[i * own + m] = level.port * w.number(i, m);
    for (std::size_t g = 0; g < a.rows; ++g) own_mic_[g * own + m] = level.acceleration * a.number(g, m);
  }
  const double sigma = 3.0 * std::numbers::ln10 / kGiveT60S;
  for (std::size_t m = broad; m < own; ++m)
    if (const Status s = design_resonant_mode(kGiveAt * fs_, sigma, 1.0, fs_, ModeRole::quasistatic, own_[m]);
        s != Status::ok)
      return s;
  return Status::ok;
}

/// The overview's `missing`, for every key and direction, taken apart; its two largest directions become the
/// give modes.
Status LiveBoard::add_give(const ModeTable& t) noexcept {
  const TableArray above = t.find("key.give_above");
  const std::size_t own = own_.size(), broad = own - kGiveModes, modes = mode_.size();
  const double k_give = own_[broad].stiffness;
  left_out_ = most_give_ = 0.0;
  for (int direction = 0; direction < kDirections; ++direction)
    for (int key = 0; key < kKeys; ++key) {
      const int u = count_[key];
      if (u == 0) continue;
      const int row = direction * strings_ + first_[key];
      // 1. Each string's speed per speed of every mode, through points and nodes.
      for (int i = 0; i < u; ++i) {
        double* const w = &scratch_[at(i) * modes];
        for (std::size_t n = 0; n < modes; ++n) w[n] = 0.0;
        const ReadsFour& r = string_reads_[at(row + i)];
        for (std::size_t b = 0; b < band_.size(); ++b) {
          const Band& x = band_[b];
          for (int j = 0; j < 4; ++j) {
            const ReadsFour& p = point_reads_[b * at(points_) + r.at[j]];
            for (int k = 0; k < 4; ++k) {
              const double c = r.weight[j] * p.weight[k];
              if (c == 0.0) continue;
              const double* g = &node_weight_[x.start + p.at[k]];
              for (int n = 0; n < x.modes; ++n)
                w[x.first + n] = fmadd(c, g[at(n) * at(x.nodes)], w[x.first + n]);
            }
          }
        }
      }
      // 2. What is missing between the key's strings.
      double missing[kMaxUnison * kMaxUnison], value[kMaxUnison], work[kMaxUnison];
      for (int i = 0; i < u; ++i)
        for (int j = 0; j <= i; ++j) {
          const std::size_t g = at(direction * kKeys + key);
          // The table's matrix is symmetric but for rounding.
          double x =
              0.5 * (above.number(g, at(i * kMaxUnison + j)) + above.number(g, at(j * kMaxUnison + i)));
          const double *a = &scratch_[at(i) * modes], *b = &scratch_[at(j) * modes];
          for (std::size_t n = 0; n < modes; ++n) x -= more_[n] * a[n] * b[n];
          for (std::size_t m = 0; m < broad; ++m)
            x -= own_weight_[at(row + i) * own + m] * own_weight_[at(row + j) * own + m] / own_[m].stiffness;
          missing[i * u + j] = missing[j * u + i] = x;
        }
      if (!la::symmetric_eigen(missing, u, value, work)) return Status::unstable;
      // 3. The largest first; symmetric_eigen gives them in ascending order, each direction a row.
      for (int i = 0; i < u; ++i) {
        const int m = u - 1 - i;
        most_give_ = std::fmax(most_give_, value[i]);
        if (m >= kGiveModes || !(value[i] > 0.0)) {
          left_out_ = std::fmax(left_out_, std::fabs(value[i]));
          continue;
        }
        const double size = std::sqrt(value[i] * k_give);
        for (int j = 0; j < u; ++j)
          own_weight_[at(row + j) * own + broad + at(m)] = size * missing[i * u + j];
      }
    }
  return Status::ok;
}

}  // namespace bdsm
