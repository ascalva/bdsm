// -- Assemblies / Piano strings (implementation): the table's storage and the formulas that fill it ---------
// OBJECT:    piano_strings.hpp's functions but configure_piano_string (a template): the rows' storage, the
//            checks, and the stiff string's numbers written into a row.
// INVARIANT: PianoStringTable::init carves exactly required_bytes(); make_piano_string writes the expressions
//            configure_string_modes, configure_cb_string, set_span_port and (for the damper)
//            set_loss_span_pair or set_loss_span_port evaluate, operation for operation, so a string built
//            from the row has their bits; nothing here allocates but init, from the arena.
// ENFORCED:  test: test_piano.cpp's "a string built from its table row is the formulas' string, bit for bit"
//            and "a string row that is not a string is refused".
// SEE:       piano_strings.hpp (what each number is); string_modes.hpp (the formulas).
//
// What a partial is comes from string_partial for both; what a row makes of it stands a second time in
// string_modes.hpp, where it goes straight into a bank. The test named above holds the two together: a change
// to one alone fails it.

#include "bdsm/assemblies/piano_strings.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace bdsm {
namespace {

/// Arrays of a row (freq_hz to pickup), each as long as the string has partials.
constexpr std::size_t kRowArrays = 8;

/// The partials unison string `unison` of `key` has below its own max_freq_hz, at most its max_modes, and no
/// more than a piano at the table's highest rate could keep, and the first one beyond. What a lower rate
/// leaves out of them is piano_string_modes' to say.
int partials(const StringKeySpec& key, int unison, int polarization) noexcept {
  return string_bank_modes(StringKey<double>::polarized(key, unison, polarization),
                           PianoStringTable::kMaxFsHz);
}

/// Every value finite and (at_least) not below lo.
bool all_at_least(std::span<const double> x, double lo) noexcept {
  return std::all_of(x.begin(), x.end(), [lo](double v) { return std::isfinite(v) && v >= lo; });
}
/// Every value finite.
bool all_finite(std::span<const double> x) noexcept {
  return std::all_of(x.begin(), x.end(), [](double v) { return std::isfinite(v); });
}

}  // namespace

// -- Checks -------------------------------------------------------------------------------------------------

/// The first field that no string can have, by its name, or nullptr: the columns' lengths first, then every
/// column, then the single numbers.
const char* invalid_field(const PianoString& row) noexcept {
  const std::size_t n = row.freq_hz.size();
  if (n == 0) return "modes";
  for (const std::span<const double> x :
       {std::span<const double>(row.decay_per_s), std::span<const double>(row.mass_kg),
        std::span<const double>(row.boundary_kg), std::span<const double>(row.hammer),
        std::span<const double>(row.damper), std::span<const double>(row.damper_rest),
        std::span<const double>(row.pickup)})
    if (x.size() != n) return "modes";
  double below = 0.0;
  for (const double f : row.freq_hz) {
    if (!(f > below) || !std::isfinite(f)) return "freq_hz";
    below = f;
  }
  if (!all_at_least(row.decay_per_s, 0.0)) return "decay_per_s";
  for (const double m : row.mass_kg)
    if (!(m > 0.0) || !std::isfinite(m)) return "mass_kg";
  if (!all_finite(row.boundary_kg)) return "boundary_kg";
  if (!all_finite(row.hammer)) return "hammer";
  if (!all_finite(row.damper)) return "damper";
  if (!all_finite(row.damper_rest)) return "damper_rest";
  if (!all_finite(row.pickup)) return "pickup";
  if (!(row.boundary_mass_kg > 0.0) || !std::isfinite(row.boundary_mass_kg)) return "boundary_mass_kg";
  if (!(row.boundary_stiffness_n_m >= 0.0) || !std::isfinite(row.boundary_stiffness_n_m))
    return "boundary_stiffness_n_m";
  for (const double psi : {row.hammer_psi, row.damper_psi, row.damper_rest_psi, row.pickup_psi})
    if (!(psi >= 0.0 && psi <= 1.0)) return "psi";
  if (!(row.damper_full_kg_s >= 0.0) || !std::isfinite(row.damper_full_kg_s)) return "damper_full_kg_s";
  if (!(row.hammer_give_m_n > 0.0) || !std::isfinite(row.hammer_give_m_n)) return "hammer_give_m_n";
  return nullptr;
}

/// The partials below 0.45 fs, counted up the row; its last one stays out, the first beyond the string's own.
int piano_string_modes(const PianoString& row, double fs_hz) noexcept {
  if (!(fs_hz > 0.0) || !std::isfinite(fs_hz)) return 0;
  // DESIGN.md keeps what lies below 0.45 fs, where the bank holds a partial to 0.1 cent and 1% of its T60.
  const double limit = 0.45 * fs_hz;
  int n = 0;
  while (n + 1 < row.modes() && row.freq_hz[static_cast<std::size_t>(n)] < limit) ++n;
  return n;
}

// -- The storage --------------------------------------------------------------------------------------------

/// What init takes from the arena for the same keys: its two loops, counting.
std::size_t PianoStringTable::required_bytes(const PianoSpec& spec) noexcept {
  std::size_t b = 0;
  for (const PianoKeySpec& k : spec.keys) {
    if (!k.present) continue;
    const int unison = std::clamp(k.key.unison, 0, kMaxUnison);
    for (int i = 0; i < unison; ++i)
      for (int pol = 0; pol < kPolarizations; ++pol)
        b += kRowArrays * Arena::bytes_for<double>(static_cast<std::size_t>(partials(k.key, i, pol)));
  }
  return b;
}

/// The columns of every row of every key that is there, zeroed; all rows empty again if they do not fit.
Status PianoStringTable::init(Arena& arena, const PianoSpec& spec) noexcept {
  for (auto& key : row_)
    for (auto& unison : key)
      for (PianoString& row : unison) row = PianoString{};
  if (required_bytes(spec) == 0) return Status::invalid_argument;
  for (int k = 0; k < kKeys; ++k) {
    if (!spec.keys[k].present) continue;
    const StringKeySpec& key = spec.keys[k].key;
    const int unison = std::clamp(key.unison, 0, kMaxUnison);
    for (int i = 0; i < unison; ++i)
      for (int pol = 0; pol < kPolarizations; ++pol) {
        const auto n = static_cast<std::size_t>(partials(key, i, pol));
        PianoString& row = row_[k][i][pol];
        for (std::span<double>* x : {&row.freq_hz, &row.decay_per_s, &row.mass_kg, &row.boundary_kg,
                                     &row.hammer, &row.damper, &row.damper_rest, &row.pickup})
          *x = arena.alloc<double>(n);
      }
  }
  if (!arena.failed()) return Status::ok;
  for (auto& key : row_)
    for (auto& unison : key)
      for (PianoString& row : unison) row = PianoString{};
  return Status::out_of_memory;
}

// -- The formulas -------------------------------------------------------------------------------------------

/// One row: partial by partial the string's own numbers and its weight at each place, then what belongs to
/// the string as a whole.
void make_piano_string(const StringKeySpec& key, int unison, int polarization, double damper_strength,
                       PianoString& row) noexcept {
  const StringPhysics s = StringKey<double>::polarized(key, unison, polarization);
  const double length = s.length_m;
  // Half of each felt's length as a fraction of the string: a hammer pushes where the string moves on average
  // over it, a damper takes energy wherever it moves (string_modes.hpp has both weights).
  const double hammer_h = 0.5 * key.hammer.width_m / length;
  const double damper_h = 0.5 * key.damper.width_m / length;
  const bool pair = key.damper.two_points;
  const SpanSigns signs = !key.damper.has_damper ? SpanSigns{}
                          : pair                 ? span_rest_signs(s, key.damper.position, damper_h)
                                                 : span_rms_signs(s, key.damper.position, damper_h);
  for (int k = 0; k < row.modes(); ++k) {
    const auto i = static_cast<std::size_t>(k);
    const int n = k + 1;
    const StringPartial p = string_partial(s, n);
    row.freq_hz[i] = p.freq_hz;
    row.decay_per_s[i] = p.decay_per_s;
    row.mass_kg[i] = p.mass_kg;
    row.boundary_kg[i] = p.boundary_kg;
    row.hammer[i] = span_averaged_weight(p.wave, p.phase, key.hammer.strike_position, hammer_h);
    row.damper[i] = row.damper_rest[i] = 0.0;
    if (key.damper.has_damper) {  // set_loss_span_pair's weights, or set_loss_span_port's
      const double x = key.damper.position;
      row.damper[i] = pair ? span_averaged_weight(p.wave, p.phase, x, damper_h)
                           : signs.of(n) * span_rms_weight(p.wave, p.phase, x, damper_h);
      if (pair) row.damper_rest[i] = signs.of(n) * span_rest_weight(p.wave, p.phase, x, damper_h);
    }
    row.pickup[i] = std::sin(p.wave * key.pickup_position + p.phase);
  }
  row.boundary_mass_kg = string_end_mass_kg(s);
  row.boundary_stiffness_n_m = s.tension_n / length;
  row.hammer_psi = key.hammer.strike_position;
  row.hammer_give_m_n = string_give(s, key.hammer.strike_position, hammer_h);
  row.damper_psi = key.damper.has_damper ? key.damper.position : 0.0;
  row.damper_rest_psi = key.damper.has_damper && pair ? damper_h / std::numbers::sqrt3 : 0.0;
  row.pickup_psi = key.pickup_position;
  row.damper_full_kg_s =
      key.damper.has_damper
          ? damper_strength * damper_c_for_t60(s, key.damper.position, key.damper.width_m, key.damper.t60_s)
          : 0.0;
}

/// Every row, and each one checked: a specification that gives no string is refused here, before any is
/// built.
Status make_piano_strings(const PianoSpec& spec, Arena& arena, PianoStringTable& table) noexcept {
  if (const Status st = table.init(arena, spec); st != Status::ok) return st;
  for (int k = 0; k < PianoStringTable::kKeys; ++k) {
    if (!spec.keys[k].present) continue;
    const StringKeySpec& key = spec.keys[k].key;
    const int unison = std::clamp(key.unison, 0, PianoStringTable::kMaxUnison);
    for (int i = 0; i < unison; ++i)
      for (int pol = 0; pol < PianoStringTable::kPolarizations; ++pol) {
        PianoString& row = table.at(k, i, pol);
        make_piano_string(key, i, pol, spec.damper_strength, row);
        if (invalid_field(row) != nullptr) return Status::invalid_argument;
      }
  }
  return Status::ok;
}

}  // namespace bdsm
