// -- Assemblies / LiveBoard: the reading of its table, and the give modes -----------------------------------
// OBJECT:    LiveBoard's plan-time work: what a table must hold, how much memory a board takes, and init():
//            the modes' steps and levels at the sample rate, and for each key and direction the two modes
//            that carry what is missing at rest.
// INVARIANT: invalid_table_field() reads nothing beyond an array that it has not measured yet, and init()
//            only a table that it has passed; a give mode's spring is never negative.
// ENFORCED:  test: test_live_board.cpp (every array missing, short, or with one bad number; the give at rest
//            of keys with one, two and three strings against a board worked out by hand).
// SEE:       live_board.hpp (the overview: the formulas and the names); full_board.hpp (the same work for the
//            full board).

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
  // 3. Points, rows and bands.
  if (const char* const bad = invalid_rows(t, kDirections * s); bad != nullptr) return bad;
  if (const char* const bad = invalid_bands(t, n); bad != nullptr) return bad;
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

/// The first array of the points and the rows that is not as it must be; the strings have `ends` ends.
const char* LiveBoard::invalid_rows(const ModeTable& t, std::size_t ends) noexcept {
  // 1. The rows, run after run in the runs' order.
  const TableArray rb = t.find("row.bridge"), ra = t.find("row.axis");
  const std::size_t rows = rb.rows;
  if (rows < 1 || rows > kMostRows || !rb.is_bytes(rows)) return "row.bridge";
  if (!ra.is_bytes(rows)) return "row.axis";
  for (std::size_t r = 0; r < rows; ++r)
    if (run_of(rb, ra, r) < 0 || (r > 0 && run_of(rb, ra, r) < run_of(rb, ra, r - 1))) return "row.bridge";
  // 2. The points: each reads the rows of its own run and no others. The table numbers them in bytes.
  const TableArray pb = t.find("point.bridge"), pa = t.find("point.axis"), c = t.find("point.row_weight");
  const std::size_t points = pb.rows;
  if (points < 1 || points > 256 || !pb.is_bytes(points)) return "point.bridge";
  if (!pa.is_bytes(points)) return "point.axis";
  if (!c.is(points, rows) || !finite(c)) return "point.row_weight";
  for (std::size_t j = 0; j < points; ++j) {
    if (run_of(pb, pa, j) < 0) return "point.bridge";
    for (std::size_t r = 0; r < rows; ++r)
      if (c.number(j, r) != 0.0 && run_of(pb, pa, j) != run_of(rb, ra, r)) return "point.row_weight";
  }
  // 3. The ends of the strings: four points each.
  const TableArray at = t.find("string.point"), w = t.find("string.point_weight");
  if (at.first == nullptr || at.numbers || at.rows != ends || at.cols != 4) return "string.point";
  if (!w.is(ends, 4) || !finite(w)) return "string.point_weight";
  for (std::size_t i = 0; i < 4 * ends; ++i)
    if (at.byte(i) >= points) return "string.point";
  return nullptr;
}

/// The first array of the bands that is not as it must be. After invalid_rows(), for as many modes.
const char* LiveBoard::invalid_bands(const ModeTable& t, std::size_t modes) noexcept {
  const TableArray first = t.find("band.first_mode"), count = t.find("band.patterns");
  const TableArray rb = t.find("row.bridge"), ra = t.find("row.axis");
  const std::size_t bands = first.rows < 2 ? 0 : first.rows - 1;
  if (bands < 1 || bands > static_cast<std::size_t>(kMostBands) || !first.is(bands + 1, 1))
    return "band.first_mode";
  if (first.number(0) != 0.0 || first.number(bands) != static_cast<double>(modes)) return "band.first_mode";
  for (std::size_t b = 0; b < bands; ++b)
    if (!(first.number(b + 1) > first.number(b)) || first.number(b) != std::floor(first.number(b)))
      return "band.first_mode";
  if (count.first == nullptr || count.numbers || count.rows != bands || count.cols != kRuns)
    return "band.patterns";
  for (std::size_t b = 0; b < bands; ++b) {
    std::size_t patterns = 0;
    for (std::size_t k = 0; k < kRuns; ++k) patterns += count.byte(b * kRuns + k);
    if (patterns < 1) return "band.patterns";
    const int name = static_cast<int>(b);
    const TableArray g = t.find(Name(name, "weight").view()), p = t.find(Name(name, "row_weight").view());
    const auto in_band = static_cast<std::size_t>(first.number(b + 1) - first.number(b));
    if (!g.is(in_band, patterns) || !finite(g)) return "band<b>.weight";
    if (!p.is(rb.rows, patterns) || !finite(p)) return "band<b>.row_weight";
    // A pattern moves the rows of its own run only: the first count[0] patterns those of run 0, and so on.
    for (std::size_t r = 0; r < rb.rows; ++r)
      for (std::size_t k = 0, q = 0; k < kRuns; ++k)
        for (std::size_t i = 0; i < count.byte(b * kRuns + k); ++i, ++q)
          if (p.number(r, q) != 0.0 && run_of(rb, ra, r) != static_cast<int>(k)) return "band<b>.row_weight";
  }
  return nullptr;
}

std::size_t LiveBoard::required_bytes(const ModeTable& t) noexcept {
  if (invalid_table_field(t) != nullptr) return 0;
  const std::size_t n = t.find("mode.freq_hz").rows, bands = t.find("band.first_mode").rows - 1;
  const std::size_t ends = kDirections * t.find("string.note").rows, mics = t.find("mic.acceleration").rows;
  const std::size_t own = t.find("own.freq_hz").rows + kGiveModes, rows = t.find("row.bridge").rows;
  std::size_t weights = 0, patterns = 0, most = 0;
  for (std::size_t b = 0; b < bands; ++b) {
    const TableArray g = t.find(Name(static_cast<int>(b), "weight").view());
    weights += g.size(), patterns += g.cols, most = std::max(most, g.cols);
  }
  // The points of all runs on all rows are more than the runs' own; what is too much is little.
  return Arena::bytes_for<ModeCoeffs>(n) + Arena::bytes_for<double>(n) + Arena::bytes_for<Band>(bands) +
         Arena::bytes_for<double>(weights) + Arena::bytes_for<double>(rows * patterns) +
         Arena::bytes_for<double>(t.find("point.bridge").rows * rows) + Arena::bytes_for<ReadsFour>(ends) +
         Arena::bytes_for<ModeCoeffs>(own) + Arena::bytes_for<double>(ends * own) +
         Arena::bytes_for<double>(mics * static_cast<std::size_t>(kDirections * kKeys) * own) +
         2 * Arena::bytes_for<double>(mics * n) +
         Arena::bytes_for<double>(static_cast<std::size_t>(kMaxUnison) * n + most) + Arena::kAlign;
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
  rows_ = static_cast<int>(t.find("row.bridge").rows);
  points_ = static_cast<int>(t.find("point.bridge").rows);
  strings_ = static_cast<int>(t.find("string.note").rows);
  mics_ = static_cast<int>(t.find("mic.acceleration").rows);
  fs_ = fs;
  const std::size_t ends = kDirections * at(strings_);
  mode_ = arena.alloc<ModeCoeffs>(n);
  more_ = arena.alloc<double>(n);
  band_ = arena.alloc<Band>(bands);
  if (arena.failed()) return Status::out_of_memory;
  const TableArray first = t.find("band.first_mode");
  std::size_t weights = 0, patterns = 0, most = 0;
  for (std::size_t b = 0; b < bands; ++b) {
    Band& x = band_[b];
    x.first = static_cast<int>(first.number(b));
    x.modes = static_cast<int>(first.number(b + 1)) - x.first;
    x.patterns = static_cast<int>(t.find(Name(static_cast<int>(b), "weight").view()).cols);
    x.start = weights, x.rows = patterns * at(rows_);
    weights += at(x.modes) * at(x.patterns), patterns += at(x.patterns),
        most = std::max(most, at(x.patterns));
  }
  pattern_weight_ = arena.alloc<double>(weights);
  row_weight_ = arena.alloc<double>(patterns * at(rows_));
  point_weight_ = arena.alloc<double>(at(points_) * at(rows_));
  end_reads_ = arena.alloc<ReadsFour>(ends);
  own_ = arena.alloc<ModeCoeffs>(own);
  own_weight_ = arena.alloc<double>(ends * own);
  own_mic_ = arena.alloc<double>(at(mics_) * at(kDirections * kKeys) * own);
  mic_accel_ = arena.alloc<double>(at(mics_) * n);
  mic_vel_ = arena.alloc<double>(at(mics_) * n);
  scratch_ = arena.alloc<double>(at(kMaxUnison) * n + most);
  if (arena.failed()) return Status::out_of_memory;
  // 2. Which string is whose, and who reads what.
  for (int k = 0; k < kKeys; ++k) first_[k] = -1, count_[k] = 0;
  const TableArray note = t.find("string.note");
  for (std::size_t s = 0; s < note.rows; ++s) {
    const int k = note.byte(s) - kBoardDescriptionLowNote;
    if (count_[k]++ == 0) first_[k] = static_cast<int>(s);
  }
  take_rows(t);
  // 3. The modes, and what is missing at rest.
  if (const Status s = take_modes(t); s != Status::ok) return s;
  if (const Status s = take_own(t); s != Status::ok) return s;
  if (const Status s = add_give(t); s != Status::ok) return s;
  ready_ = true;
  return Status::ok;
}

/// The runs, their points' weights on the rows, and which points the strings' ends read. The points are
/// numbered anew, run after run, so that a run's weights are one matrix.
void LiveBoard::take_rows(const ModeTable& t) noexcept {
  const TableArray rb = t.find("row.bridge"), ra = t.find("row.axis");
  const TableArray pb = t.find("point.bridge"), pa = t.find("point.axis"), c = t.find("point.row_weight");
  const TableArray which = t.find("string.point"), weight = t.find("string.point_weight");
  std::uint16_t renamed[256] = {};  // the table's number of a point -> this board's
  int row = 0, point = 0;
  std::size_t start = 0;
  for (int k = 0; k < kRuns; ++k) {
    Run& x = run_[k];
    x = {row, 0, point, 0, start};
    for (std::size_t r = 0; r < at(rows_); ++r) x.rows += run_of(rb, ra, r) == k ? 1 : 0;
    for (std::size_t j = 0; j < at(points_); ++j) {
      if (run_of(pb, pa, j) != k) continue;
      renamed[j] = static_cast<std::uint16_t>(point + x.points++);
      for (int r = 0; r < x.rows; ++r) point_weight_[start++] = c.number(j, at(row + r));
    }
    row += x.rows, point += x.points;
  }
  for (std::size_t i = 0; i < end_reads_.size(); ++i)
    for (std::size_t k = 0; k < 4; ++k) {
      end_reads_[i].at[k] = renamed[which.byte(4 * i + k)];
      end_reads_[i].weight[k] = weight.number(i, k);
    }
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
    const TableArray p = t.find(Name(static_cast<int>(b), "row_weight").view());
    for (std::size_t i = 0; i < p.size(); ++i) row_weight_[x.rows + i] = p.number(i / p.cols, i % p.cols);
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
      double* const out = &pattern_weight_[x.start + at(i) * at(x.patterns)];
      for (std::size_t k = 0; k < at(x.patterns); ++k) out[k] = level.port * g.number(at(i), k);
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
  const std::size_t own = own_.size(), broad = own - kGiveModes, ends = kDirections * at(strings_);
  for (double& x : own_weight_) x = 0.0;
  for (double& x : own_mic_) x = 0.0;
  for (std::size_t m = 0; m < broad; ++m) {
    Level level;
    if (const Status s = step_of(f.number(m), d.number(m), 1.0, fs_, ModeRole::plain, own_[m], level);
        s != Status::ok)
      return s;
    for (std::size_t i = 0; i < ends; ++i) own_weight_[i * own + m] = level.port * w.number(i, m);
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
  double* const e = &scratch_[at(kMaxUnison) * modes];
  left_out_ = most_give_ = 0.0;
  for (int direction = 0; direction < kDirections; ++direction)
    for (int key = 0; key < kKeys; ++key) {
      const int u = count_[key];
      if (u == 0) continue;
      const int end = direction * strings_ + first_[key];
      // 1. Each string's speed per speed of every mode, through rows and patterns.
      for (int i = 0; i < u; ++i) {
        double* const w = &scratch_[at(i) * modes];
        for (const Band& x : band_) {
          for (int p = 0; p < x.patterns; ++p) e[p] = 0.0;
          for (int r = 0; r < rows_; ++r) {
            const double c = end_weight(end + i, r);
            if (c == 0.0) continue;  // a row of another run
            const double* const row = &row_weight_[x.rows + at(r) * at(x.patterns)];
            for (int p = 0; p < x.patterns; ++p) e[p] = fmadd(c, row[p], e[p]);
          }
          for (int n = 0; n < x.modes; ++n) {
            const double* const g = &pattern_weight_[x.start + at(n) * at(x.patterns)];
            double s = 0.0;
            for (int p = 0; p < x.patterns; ++p) s = fmadd(g[p], e[p], s);
            w[x.first + n] = s;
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
            x -= own_weight_[at(end + i) * own + m] * own_weight_[at(end + j) * own + m] / own_[m].stiffness;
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
          own_weight_[at(end + j) * own + broad + at(m)] = size * missing[i * u + j];
      }
    }
  return Status::ok;
}

}  // namespace bdsm
