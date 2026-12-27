// -- Assemblies / Piano strings (implementation): the table's storage and the formulas that fill it ---------
// OBJECT:    piano_strings.hpp's functions but configure_piano_string (a template): the rows' storage, the
//            checks, and the stiff string's numbers written into a row.
// INVARIANT: PianoStringTable::init carves exactly required_bytes(); make_piano_string writes the expressions
//            configure_string_modes, configure_cb_string, set_span_port and (for the damper)
//            set_loss_span_pair or set_loss_span_port evaluate, operation for operation, so a string built
//            from the row has their bits; nothing here allocates but init, from the arena.
// ENFORCED:  structural (required_bytes and init go through the same strings and the same columns:
//            for_each_string, columns); test: test_piano.cpp's "a string built from its table row is the
//            formulas' string, bit for bit" and "a string row that is not a string is refused".
// SEE:       piano_strings.hpp (what each number is); string_modes.hpp (the formulas).
//
// Overview. A piano has some 236 strings, and each vibrates in two directions, so the table has 472 rows. A
// row holds a string as numbers: for each partial its pitch, its loss, its mass and how far it moves wherever
// something touches the string, and a few numbers for the string as a whole. make_piano_strings fills it in
// three steps: it takes the memory (PianoStringTable::init), works every row out from the wire and the felts
// (make_piano_string), and checks each one (invalid_field), so that what is no string is refused here and not
// when the piano is built from it.
//
// What a partial is comes from string_partial for both; what a row makes of it stands a second time in
// string_modes.hpp, where it goes straight into a bank. The test named above holds the two together: a change
// to one alone fails it.

#include "bdsm/assemblies/piano_strings.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace bdsm {
namespace {

// ===========================================================================================================
// What goes through all strings, and through all columns of one
// ===========================================================================================================

/// Calls f(key, string, polarization) for every row that the piano of spec has: the keys that are present,
/// each one's strings, the two directions of each.
template <class F>
void for_each_string(const PianoSpec& spec, F&& f) noexcept {
  for (int key = 0; key < PianoStringTable::kKeys; ++key) {
    if (!spec.keys[key].present) continue;
    const int strings = std::clamp(spec.keys[key].key.unison, 0, PianoStringTable::kMaxUnison);
    for (int string = 0; string < strings; ++string)
      for (int polarization = 0; polarization < PianoStringTable::kPolarizations; ++polarization)
        f(key, string, polarization);
  }
}

/// The columns of a row, each with a number for every partial. Whoever goes through all of them asks here, so
/// that a new column is one line.
template <class Row>
constexpr auto columns(Row& row) noexcept {
  return std::array{&row.freq_hz, &row.decay_per_s, &row.mass_kg,     &row.boundary_kg,
                    &row.hammer,  &row.damper,      &row.damper_rest, &row.pickup};
}

/// How long the columns of a string are: the partials it has below its own max_freq_hz, at most its
/// max_modes, and no more than a piano at the table's highest rate could keep, and the first one beyond. What
/// a lower rate leaves out of them is piano_string_modes' to say.
std::size_t column_length(const StringKeySpec& key, int unison, int polarization) noexcept {
  const StringPhysics wire = StringKey<double>::polarized(key, unison, polarization);
  return static_cast<std::size_t>(string_bank_modes(wire, PianoStringTable::kMaxFsHz));
}

/// Finite and above zero; false for a NaN.
bool finite_positive(double x) noexcept { return std::isfinite(x) && x > 0.0; }
/// Finite and not below zero; false for a NaN.
bool finite_nonnegative(double x) noexcept { return std::isfinite(x) && x >= 0.0; }

/// Whether every number of a column passes a test.
template <class Test>
bool every(std::span<const double> column, Test&& test) noexcept {
  return std::all_of(column.begin(), column.end(), test);
}

}  // namespace

// ===========================================================================================================
// Checks
// ===========================================================================================================

/// The first field that no string can have, by its name, or nullptr: the columns' lengths first, then every
/// column, then the single numbers.
const char* invalid_field(const PianoString& row) noexcept {
  // 1. The columns: all as long as the first, which has a partial at least.
  if (row.freq_hz.empty()) return "modes";
  for (const std::span<double>* column : columns(row))
    if (column->size() != row.freq_hz.size()) return "modes";

  // 2. What is in them.
  const auto finite = [](double x) { return std::isfinite(x); };
  double below = 0.0;
  for (const double f : row.freq_hz) {
    if (!(f > below) || !std::isfinite(f)) return "freq_hz";  // they rise
    below = f;
  }
  if (!every(row.decay_per_s, finite_nonnegative)) return "decay_per_s";
  if (!every(row.mass_kg, finite_positive)) return "mass_kg";
  if (!every(row.boundary_kg, finite)) return "boundary_kg";
  if (!every(row.hammer, finite)) return "hammer";
  if (!every(row.damper, finite)) return "damper";
  if (!every(row.damper_rest, finite)) return "damper_rest";
  if (!every(row.pickup, finite)) return "pickup";

  // 3. The string as a whole. Each psi is a place on it, from 0 at the agraffe to 1 at the bridge.
  if (!finite_positive(row.boundary_mass_kg)) return "boundary_mass_kg";
  if (!finite_nonnegative(row.boundary_stiffness_n_m)) return "boundary_stiffness_n_m";
  for (const double psi : {row.hammer_psi, row.damper_psi, row.damper_rest_psi, row.pickup_psi})
    if (!(psi >= 0.0 && psi <= 1.0)) return "psi";
  if (!finite_nonnegative(row.damper_full_kg_s)) return "damper_full_kg_s";
  if (!finite_positive(row.hammer_give_m_n)) return "hammer_give_m_n";
  return nullptr;
}

/// The partials below 0.45 fs, counted up the row; its last one stays out, the first beyond the string's own.
int piano_string_modes(const PianoString& row, double fs_hz) noexcept {
  if (!(fs_hz > 0.0) || !std::isfinite(fs_hz)) return 0;
  // DESIGN.md keeps what lies below 0.45 fs, where the bank holds a partial to 0.1 cent and 1% of its T60.
  const double limit = 0.45 * fs_hz;
  int modes = 0;
  while (modes + 1 < row.modes() && row.freq_hz[static_cast<std::size_t>(modes)] < limit) ++modes;
  return modes;
}

// ===========================================================================================================
// The storage
// ===========================================================================================================

/// What init takes from the arena for the same strings.
std::size_t PianoStringTable::required_bytes(const PianoSpec& spec) noexcept {
  std::size_t bytes = 0;
  for_each_string(spec, [&](int key, int unison, int polarization) noexcept {
    const PianoString row{};  // for the number of its columns
    const std::size_t length = column_length(spec.keys[key].key, unison, polarization);
    bytes += columns(row).size() * Arena::bytes_for<double>(length);
  });
  return bytes;
}

/// The columns of every row of every key that is there, zeroed; all rows empty again if they do not fit.
Status PianoStringTable::init(Arena& arena, const PianoSpec& spec) noexcept {
  const auto empty_all_rows = [this]() noexcept {
    for (auto& key : row_)
      for (auto& unison : key)
        for (PianoString& row : unison) row = PianoString{};
  };
  empty_all_rows();
  if (required_bytes(spec) == 0) return Status::invalid_argument;
  for_each_string(spec, [&](int key, int unison, int polarization) noexcept {
    const std::size_t length = column_length(spec.keys[key].key, unison, polarization);
    for (std::span<double>* column : columns(at(key, unison, polarization)))
      *column = arena.alloc<double>(length);
  });
  if (!arena.failed()) return Status::ok;
  empty_all_rows();
  return Status::out_of_memory;
}

// ===========================================================================================================
// The formulas
// ===========================================================================================================

namespace {

/// The signs of a damper's weights, for every partial of a string: a root mean square has none of its own,
/// and partials with unlike signs do not add up under the felt (string_modes.hpp). half_felt is half of the
/// felt's length, as a part of the string.
SpanSigns damper_signs(const DamperKeySpec& damper, const StringPhysics& wire, double half_felt) noexcept {
  if (!damper.has_damper) return SpanSigns{};
  return damper.two_points ? span_rest_signs(wire, damper.position, half_felt)
                           : span_rms_signs(wire, damper.position, half_felt);
}

}  // namespace

/// One row: partial by partial the string's own numbers and its weight at each place, then what belongs to
/// the string as a whole, then its damper.
void make_piano_string(const StringKeySpec& key, int unison, int polarization, double damper_strength,
                       PianoString& row) noexcept {
  const StringPhysics wire = StringKey<double>::polarized(key, unison, polarization);
  // Half of each felt's length, as a part of the string: a hammer pushes where the string moves on average
  // over it, a damper takes energy wherever it moves (string_modes.hpp has both weights).
  const double half_hammer = 0.5 * key.hammer.width_m / wire.length_m;
  const double half_damper = 0.5 * key.damper.width_m / wire.length_m;
  const SpanSigns signs = damper_signs(key.damper, wire, half_damper);

  // 1. The partials.
  for (int n = 1; n <= row.modes(); ++n) {
    const auto i = static_cast<std::size_t>(n - 1);
    const StringPartial partial = string_partial(wire, n);
    row.freq_hz[i] = partial.freq_hz;
    row.decay_per_s[i] = partial.decay_per_s;
    row.mass_kg[i] = partial.mass_kg;
    row.boundary_kg[i] = partial.boundary_kg;
    row.hammer[i] =
        span_averaged_weight(partial.wave, partial.phase, key.hammer.strike_position, half_hammer);
    row.pickup[i] = std::sin(partial.wave * key.pickup_position + partial.phase);

    // Under the damper: set_loss_span_pair's two weights for a felt with two points, set_loss_span_port's one
    // for a felt with a single point. They stand here, and not in a function of their own, for their last
    // digit's sake: on a Mac the compiler takes the sine and the cosine of one angle together where it finds
    // them in one stretch of code, and the sine of such a pair is not always sin's to the last bit. The test
    // of the rows against the formulas' string would tell.
    row.damper[i] = row.damper_rest[i] = 0.0;
    if (key.damper.has_damper) {
      const double x = key.damper.position;
      row.damper[i] = key.damper.two_points
                          ? span_averaged_weight(partial.wave, partial.phase, x, half_damper)
                          : signs.of(n) * span_rms_weight(partial.wave, partial.phase, x, half_damper);
      if (key.damper.two_points)
        row.damper_rest[i] = signs.of(n) * span_rest_weight(partial.wave, partial.phase, x, half_damper);
    }
  }

  // 2. The string as a whole.
  row.boundary_mass_kg = string_end_mass_kg(wire);
  row.boundary_stiffness_n_m = wire.tension_n / wire.length_m;
  row.hammer_psi = key.hammer.strike_position;
  row.hammer_give_m_n = string_give(wire, key.hammer.strike_position, half_hammer);
  row.pickup_psi = key.pickup_position;

  // 3. Its damper: where it lies, and how hard it brakes at rest on the string.
  row.damper_psi = row.damper_rest_psi = row.damper_full_kg_s = 0.0;
  if (!key.damper.has_damper) return;
  row.damper_psi = key.damper.position;
  if (key.damper.two_points) row.damper_rest_psi = half_damper / std::numbers::sqrt3;
  row.damper_full_kg_s =
      damper_strength * damper_c_for_t60(wire, key.damper.position, key.damper.width_m, key.damper.t60_s);
}

/// Every row, and each one checked: a specification that gives no string is refused here, before any is
/// built. The rows after the refused one stay as init left them.
Status make_piano_strings(const PianoSpec& spec, Arena& arena, PianoStringTable& table) noexcept {
  if (const Status st = table.init(arena, spec); st != Status::ok) return st;
  Status status = Status::ok;
  for_each_string(spec, [&](int key, int unison, int polarization) noexcept {
    if (status != Status::ok) return;
    PianoString& row = table.at(key, unison, polarization);
    make_piano_string(spec.keys[key].key, unison, polarization, spec.damper_strength, row);
    if (invalid_field(row) != nullptr) status = Status::invalid_argument;
  });
  return status;
}

}  // namespace bdsm
