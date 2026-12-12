// T4: stability fuzz. Random scenes (banks with 1-16 ports, a few with 17-32, rigid bodies,
// one-port damped elements on banks (ADR-0002 5.3: bilinear Kelvin-Voigt modes, some lossless),
// Craig-Bampton strings on hosts, rigid and spring-damper junctions, Hunt-Crossley contacts,
// random impulses), 1 s each. Pass: no NaN or Inf, and stored energy bounded by the initial energy
// plus the input work at every step,
//
//   E_k - E_0 - W_k - sum_{j<=k, impulse} min(|r_j|, cap S_j)
//       <= tol (E_0 + max(W_k, 0)) + 100 eps sum_{j<=k} G_j,
//
// with tol = 1e-2, eps = FLT_EPSILON, cap = 100 eps in float and tol = 1e-9, eps = DBL_EPSILON,
// cap = tol in double. G_j is step j's gross port work: rounding acts on the efforts and flows
// every solve handles, so it grows with sum G, while a structural energy source grows with the
// stored energy and fails the bound (ADR-0001 section 7).
// r_j = dE_j - (W_j - D_j) is the audit's residual on the (about ten) steps that carry an
// impulse, and S_j that step's energy scale: the input work's own rounding, up to cap S_j, is
// not counted as excess. (The float cap was tol, 1% of S_j, until external work booked at 98%
// of the truth passed.) An impulse on a port held by nearly redundant rigid rows does
// rounding-level work, amplified by the rows' conditioning (up to about 1000 eps G seen),
// which no fixed multiple of eps G bounds; a resting scene then failed at its first step.
// The double run also checks the per-step balance on steps whose contact solve converged,
// and every contact's actual work F dd - (V(d+) - V(d)) >= 0 on every step, converged or not.
// Newton non-convergences are reported, not failed: the random contacts span regimes far
// stiffer and faster than any instrument. T3 (the hammer) requires zero non-convergences.
//
// PM_FUZZ_SCENES sets the scene count of the audio path's sample type, pm::sample_t: double, or
// float in the float configuration (default 1000; the fuzz-full ctest entry runs 10000). The
// other type's run takes a tenth of it, or all of it from 10000 scenes up (so fuzz-full runs
// both types, and the double energy criterion, on all of its scenes). PM_FUZZ_FLOAT_SCENES and
// PM_FUZZ_DOUBLE_SCENES override the float and the double count. Any count from 1 up is a valid
// run: both types make the same checks on their counts (check_t4), the ones that confirm what
// the fuzz reached from 50 scenes run up; the T4_fuzz_quick ctest entry runs 10 (1 in the
// tenth's type).
//
// T4 with sub-stepped keys (ADR-0002 9.4's T4 row, "fuzz with random sub-stepped components"):
// T4's random hosts, drawn as above, each with one to three piano keys whose hammer, strings and
// felt contacts run K = 1-8 sub-steps per host step (ADR-0002 6.2; the keys draw from their own
// stream, so the host is the plain scene's): notes C2-C8 from the piano table, unison 1-3, felt
// lambda 0.1-1 s/m, half of the keys up to F6 with the table's damper (lifted at a strike or
// resting through it, released with ramps, half-pedal values and lifts off the tick grid). Each
// key's strings sit on a bridge, a board's driving point (5 g-1 kg, 50-5000 kg/s, 1e4-1e7 N/m;
// at times shared by two keys), which up to two junctions join to T4's random banks; hammers are
// thrown at 0.3-100 m/s with uneven unison onsets (restrikes in contact included), and known
// efforts act on the fast strings, the hammers and the host's sub-stepped strings. Half a second
// each at 44.1, 48 or 96 kHz. A strike sets states directly (the hammer's flow, the contacts'
// compressions): its change of stored energy is input. Double checks T4's bound, the per-step
// balance on every step, every contact's passivity, and no unconverged step and no Newton failure
// anywhere (ADR-0002 9.4's T3 row: zero failures); float, as T4's float case, the bound and the
// counts (its failures reported: ADR-0002 6.5 in float). The scene counts are a tenth of T4's
// (scene_count_for), at least one. Keys put straight on T4's random banks (modal masses down to
// 0.1 g) move their bridge at up to tens of m/s, where the passes' fixed point needs up to six
// runs (P_max is four): about one running key-step in 12,000 then misses 5.4's tolerance
// (PROGRESS.md, the A6 review entry); no bridge of 50 kg/s or more comes near.
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <memory>
#include <random>
#include <span>
#include <string>
#include <type_traits>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "pm/assemblies/dampers.hpp"
#include "pm/assemblies/piano_tables.hpp"
#include "pm/assemblies/string_key.hpp"
#include "pm/config.hpp"
#include "pm/junctions/cluster.hpp"
#include "pm/resonators/mode_design.hpp"
#include "pm/resonators/string_modes.hpp"
#include "pm/rt/arena.hpp"

#include "test_util.hpp"

namespace {

/// The environment variable, or nullptr. (MSVC deprecates getenv, C4996; a test reading its
/// own configuration is the intended use.)
const char* env_value(const char* name) {
#if defined(_MSC_VER)
#pragma warning(push)
#pragma warning(disable : 4996)
#endif
  return std::getenv(name);
#if defined(_MSC_VER)
#pragma warning(pop)
#endif
}

int env_count(const char* name, int fallback) {
  const char* env = env_value(name);
  return env != nullptr ? std::max(1, std::atoi(env)) : fallback;
}

int scene_count() { return env_count("PM_FUZZ_SCENES", 1000); }

/// T4's scene count for sample type T (see the file comment).
template <class T>
int scene_count_for() {
  const int n = scene_count();
  const int other = n >= 10000 ? n : std::max(1, n / 10);
  return env_count(std::is_same_v<T, float> ? "PM_FUZZ_FLOAT_SCENES" : "PM_FUZZ_DOUBLE_SCENES",
                   std::is_same_v<T, pm::sample_t> ? n : other);
}

/// T4's energy bound for sample type T: tolerance on E0 + W+, and the rounding unit on sum G.
template <class T>
struct EnergyBound {
  static constexpr bool kFloat = sizeof(T) == sizeof(float);
  static constexpr double kTol = kFloat ? 1e-2 : 1e-9;
  static constexpr double kEps = kFloat ? static_cast<double>(std::numeric_limits<float>::epsilon())
                                        : std::numeric_limits<double>::epsilon();
  /// Cap on an impulse step's forgiven residual, per unit of the step's energy scale. Double:
  /// tol, which the per-step balance check enforces on its own. Float has no per-step check,
  /// and tol = 1e-2 forgave real errors of about 1% of S_j on every impulse step (external
  /// work booked at 98% of the truth passed); its cap is 100 FLT_EPSILON, a rounding level.
  static constexpr double kImpulseCap = kFloat ? 100.0 * kEps : kTol;
  /// The part of an impulse step's audit residual r = dE - (W - D) that the bound does not
  /// count as excess: the input work's own rounding, up to kImpulseCap times the step's energy
  /// scale. A larger residual is an error, not rounding, and stays in the excess.
  static double impulse_rounding(double residual, double step_scale) {
    return std::fmin(std::fabs(residual), kImpulseCap * step_scale);
  }
  /// The excess E - E0 - W, less the input work's own rounding (input_rounding: the sum of
  /// impulse_rounding over the impulse steps), as a fraction of the allowance
  /// tol (E0 + W+) + 100 eps sum G: the scene passes while this stays <= 1.
  static double ratio(double energy, double e0, double w_in, double gross_cum, double input_rounding) {
    return (energy - e0 - w_in - input_rounding) /
           (kTol * (e0 + std::fmax(w_in, 0.0)) + 100.0 * kEps * gross_cum + 1e-300);
  }
};

/// A step's energy scale: stored energy before and after, input plus dissipation, and the
/// gross port work of this and the previous step (a rigid junction projects away the
/// previous step's rounding residual; ADR-0001 section 7).
double step_scale(double eb, double ea, const pm::ClusterAudit& au, double prev_gross) {
  return std::fmax(std::fmax(std::fmax(eb, ea), std::fabs(au.ext_work) + au.dissipated),
                   std::fmax(std::fmax(au.gross_work, prev_gross), 1e-30));
}

struct FuzzStats {
  int scenes = 0;
  int rejected = 0;  // prepare() refused the topology (redundant rigid constraints)
  int nonfinite = 0;
  int energy_violations = 0;
  double worst_energy_ratio = 0.0;  // max over steps of EnergyBound::ratio (pass < 1)
  std::uint64_t worst_energy_seed = 0;
  double worst_balance_error = 0.0;  // double scenes only, steps whose contact solve converged
  std::uint64_t worst_balance_seed = 0;
  double worst_passivity = 0.0;  // double: most negative per-contact F dd - dV over the step scale
  std::uint64_t worst_passivity_seed = 0;
  int passivity_violations = 0;  // double: scenes with a contact below -1e-9 of the step scale
  // Steps whose booked dissipation is negative (below -1e-12 of the step scale): energy
  // booked as negative dissipation balances exactly, so the balance alone cannot see it.
  std::uint64_t negative_dissipation_steps = 0;
  double worst_dissipation = 0.0;  // most negative step dissipation over the step scale
  std::uint64_t newton_failures = 0;
  std::uint64_t contact_steps = 0;
  std::uint64_t unconverged_steps = 0;
  std::uint64_t bad_contact_states = 0;  // inactive contacts with F != 0 or converged false
  int max_bank_ports = 0;
  int banks_with_elements = 0;
  int elements = 0;
  // Sub-stepped keys (T4 with sub-stepped keys): what the scenes built and reached.
  int keys = 0;
  int damped_keys = 0;
  unsigned k_seen = 0;                      // bit K set: a key at K sub-steps ran
  std::uint64_t group_steps = 0;            // key-steps
  std::uint64_t group_active_steps = 0;     // ... whose fast side ran (a live or closable contact)
  std::uint64_t partial_contact_steps = 0;  // ... whose contact closed or opened inside the step
  std::uint64_t engaged_steps = 0;          // ... with a damper's dashpot engaged
  std::uint64_t failed_group_steps = 0;     // ... counted as a Newton failure (or a fallback)
  std::vector<std::uint64_t> failed_seeds;  // the first scenes with an unconverged step
  std::uint64_t damper_commits = 0;         // the groups' commits of a dashpot's c
  std::uint64_t strikes = 0;
  std::uint64_t strikes_in_contact = 0;  // ... with a contact of the key compressed
  std::uint64_t known_efforts = 0;
  std::uint64_t over_pmax_steps = 0;  // host steps with more than P_max host solves (6.10)
  std::uint64_t lift_failures = 0;    // lift_now whose host update failed
  int max_runs = 0;
  int max_solves = 0;
};

/// One piano key of a T4 scene with sub-stepped keys: StringKey's sub-stepped parts (its init(),
/// without the board: the strings sit on the scene's host ports) built from the Cluster API.
template <class T>
struct FuzzKey {
  pm::StringKeySpec spec;
  int K = 1;
  int unison = 1;
  bool damped = false;
  std::unique_ptr<pm::HeapArena> arena;
  pm::ModalBank<T> hammer;
  pm::CBString<T> str[6];
  pm::Cluster<T> fast;
  pm::SubstepGroup<T> group;
  int con[3] = {-1, -1, -1};
  int outer[6] = {-1, -1, -1, -1, -1, -1};  // the host's string index of each fast string
  int host_bank[6] = {};                    // ... and its host port and weight there
  int host_port[6] = {};
  double weight[6] = {};
  double c_full[6] = {};
  int damper = -1;  // the scene driver's damper
  int bridge = -1;  // its bridge (Scene::bridges)
  [[nodiscard]] int strings() const { return 2 * unison; }
};

/// A key's event at a host step (before the step): a strike, a lift (lift_now) or an engagement
/// (set_engagement, staged for the next control tick), or a known effort.
struct KeyEvent {
  enum Kind { strike, lift, engage, fast_string_effort, hammer_effort, host_string_effort };
  int step = 0;
  int key = 0;
  Kind kind = strike;
  double value = 0.0;  // the speed, the engagement or the effort
  int string = 0;      // a fast string (its index in the key)
  int port = 0;        // its interior port
  double off[3] = {};  // a strike's extra gap per contact, in host samples of travel
};

template <class T>
struct Scene {
  std::vector<std::unique_ptr<pmtest::OwnedBank<T>>> banks;
  std::vector<std::unique_ptr<pmtest::OwnedString<T>>> strings;
  std::unique_ptr<pmtest::OwnedCluster<T>> oc;
  struct Input {
    int step;
    bool to_string;
    int owner;
    int port;
    double effort;
  };
  std::vector<Input> inputs;
  // Sub-stepped keys (none in T4's plain scenes), their bridges and the driver of their dampers.
  std::vector<std::unique_ptr<FuzzKey<T>>> keys;
  std::vector<std::unique_ptr<pmtest::OwnedBank<T>>> bridges;
  std::unique_ptr<pm::HeapArena> driver_arena;
  std::unique_ptr<pm::DamperDriver<T>> driver;
  std::vector<KeyEvent> key_events;
};

double log_uniform(std::mt19937_64& rng, double lo, double hi) {
  std::uniform_real_distribution<double> u(std::log(lo), std::log(hi));
  return std::exp(u(rng));
}

constexpr int kMaxFuzzBanks = 4;
constexpr int kMaxFuzzPorts = 32;     // ModalBank::kMaxPorts: the generic kernels (P > 4) run too
constexpr int kCommonFuzzPorts = 16;  // most banks draw 1-16 ports; about 8% draw 17-32
constexpr int kMaxFuzzElements = 4;   // one-port elements per bank (half the banks have some)
constexpr int kMaxFuzzStrings = 3;
constexpr int kMaxFuzzContacts = 3;
constexpr int kMaxFuzzKeys = 3;  // sub-stepped keys per scene (T4 with sub-stepped keys)

/// A key's fast side, as StringKey::init builds a sub-stepped key's (the hammer, the polarized
/// strings with the strike, pickup and, damped, felt ports, the fast cluster with the felt contacts
/// and the group), at K sub-steps of the host rate fs. False if a part refuses.
template <class T>
bool build_key(FuzzKey<T>& k, int note, int K, int unison, bool damped, double lambda, double fs) {
  k.spec = pm::default_piano_key(note, fs);
  k.spec.unison = unison;
  k.spec.substeps = K;
  k.spec.hammer.felt_lambda_s_m = lambda;
  k.spec.damper = pm::default_piano_damper(note);
  k.damped = damped && k.spec.damper.has_damper;
  if (!k.damped) k.spec.damper.has_damper = false;
  k.K = K;
  k.unison = unison;
  const double fsf = K * fs;
  const int ns = k.strings();
  const int P = k.damped ? 3 : 2;
  int total = 0;
  for (int s = 0; s < ns; ++s)
    total += pm::string_mode_count(pm::StringKey<T>::polarized(k.spec, s / 2, s % 2), fs);
  typename pm::Cluster<T>::Capacity fc;
  fc.banks = 1;
  fc.strings = ns;
  fc.ports = 1 + ns;
  fc.junctions = 0;
  fc.contacts = unison;
  fc.terms = 3 * unison;
  fc.host_ports = 0;
  fc.substep_groups = 0;
  std::size_t bytes = pm::ModalBank<T>::required_bytes(1, 1) + pm::Cluster<T>::required_bytes(fc) +
                      pm::SubstepGroup<T>::required_bytes(total, K, k.damped ? total : 0) +
                      16 * pm::Arena::kAlign;
  for (int s = 0; s < ns; ++s)
    bytes += pm::CBString<T>::required_bytes(
        pm::string_mode_count(pm::StringKey<T>::polarized(k.spec, s / 2, s % 2), fs), P);
  k.arena = std::make_unique<pm::HeapArena>(bytes);
  pm::ModeCoeffs hc;
  if (k.hammer.init(*k.arena, 1, 1, fsf) != pm::Status::ok) return false;
  if (pm::design_rigid_body(k.spec.hammer.mass_kg, fsf, hc) != pm::Status::ok) return false;
  k.hammer.set_mode(0, hc);
  k.hammer.set_weight(0, 0, 1.0);
  k.hammer.prepare();
  const double pos[3] = {k.spec.hammer.strike_position, k.spec.pickup_position, k.spec.damper.position};
  for (int s = 0; s < ns; ++s) {
    const pm::StringPhysics sp = pm::StringKey<T>::polarized(k.spec, s / 2, s % 2);
    if (k.str[s].init(*k.arena, pm::string_mode_count(sp, fs), P, fsf) != pm::Status::ok) return false;
    if (pm::configure_cb_string(k.str[s], sp, std::span<const double>(pos, static_cast<std::size_t>(P))) !=
        pm::Status::ok)
      return false;
    if (k.spec.hammer.width_m > 0.0 && pm::set_span_port(k.str[s], sp, 0, k.spec.hammer.strike_position,
                                                         k.spec.hammer.width_m) != pm::Status::ok)
      return false;
    if (!k.damped) continue;
    k.c_full[s] =
        pm::damper_c_for_t60(sp, k.spec.damper.position, k.spec.damper.width_m, k.spec.damper.t60_s);
    if (pm::configure_damper(k.str[s], sp, 2, k.spec.damper, k.c_full[s]) != pm::Status::ok) return false;
  }
  if (k.fast.init(*k.arena, fc, fsf) != pm::Status::ok) return false;
  if (k.group.init(*k.arena, &k.fast, K, total, k.damped ? total : 0) != pm::Status::ok) return false;
  const int ph = k.fast.bank_port(k.fast.add_bank(&k.hammer), 0);
  const double theta = pm::hammer_tilt_rad(k.spec.hammer.horizontal_fraction);
  for (int i = 0; i < unison; ++i) {
    const int sv = k.fast.add_string(&k.str[2 * i]);
    const int sh = k.fast.add_string(&k.str[2 * i + 1]);
    if (sv < 0 || sh < 0) return false;
    const pm::Term row[3] = {{ph, 1.0},
                             {k.fast.string_port(sv, 0), -std::cos(theta)},
                             {k.fast.string_port(sh, 0), -std::sin(theta)}};
    k.con[i] = k.fast.add_contact(row, k.spec.hammer.felt_law());
    if (k.con[i] < 0) return false;
  }
  return true;
}

/// StringKey::strike with uneven unison onsets: the nearest string two host samples of travel
/// above the hammer, each contact's gap widened by off[i] host samples of travel more.
template <class T>
void strike_key(FuzzKey<T>& k, double speed, const double* off, double fs) {
  const double gap = 2.0 * speed / fs;
  double dmax = -std::numeric_limits<double>::infinity();
  for (int i = 0; i < k.unison; ++i) dmax = std::fmax(dmax, k.fast.contact_state(k.con[i]).compression);
  for (int i = 0; i < k.unison; ++i) {
    const double d = k.fast.contact_state(k.con[i]).compression;
    k.fast.set_contact_compression(k.con[i], d - dmax - gap - off[i] * speed / fs);
  }
  k.hammer.set_state(0, 0.0, speed);
}

template <class T>
bool build_scene(Scene<T>& sc, std::uint64_t seed, double fs, double duration_s, bool with_keys = false) {
  std::mt19937_64 rng(seed);
  std::uniform_real_distribution<double> uni(0.0, 1.0);
  auto irand = [&](int lo, int hi) { return std::uniform_int_distribution<int>(lo, hi)(rng); };
  // Wide banks and one-port elements draw from their own stream, so the rest of a scene draws
  // as it did before they existed (a wide bank's extra weights excepted).
  std::mt19937_64 erng(seed ^ 0x5DEECE66DULL);
  auto eirand = [&](int lo, int hi) { return std::uniform_int_distribution<int>(lo, hi)(erng); };

  const int n_banks = irand(1, kMaxFuzzBanks);
  for (int b = 0; b < n_banks; ++b) {
    const bool rigid = uni(rng) < 0.15;
    const int modes = rigid ? 1 : irand(1, 24);
    int ports = irand(1, kCommonFuzzPorts);
    if (std::uniform_real_distribution<double>(0.0, 1.0)(erng) < 0.08)
      ports = eirand(kCommonFuzzPorts + 1, kMaxFuzzPorts);
    const int elements = eirand(0, 1) == 0 ? 0 : eirand(1, kMaxFuzzElements);
    auto ob = std::make_unique<pmtest::OwnedBank<T>>(modes, ports, fs, elements);
    for (int n = 0; n < modes; ++n) {
      pm::ModeCoeffs c;
      const double mass = log_uniform(rng, 1e-4, 10.0);
      pm::Status st;
      if (rigid) {
        st = pm::design_rigid_body(mass, fs, c);
      } else {
        const double f = log_uniform(rng, 20.0, 0.45 * fs);
        const double sigma = uni(rng) < 0.2 ? 0.0 : pm::decay_from_t60(log_uniform(rng, 0.02, 60.0));
        st = pm::design_resonant_mode(f, sigma, mass, fs, c);
      }
      if (st != pm::Status::ok) return false;
      ob->bank.set_mode(n, c);
      for (int p = 0; p < ports; ++p) ob->bank.set_weight(p, n, 2.0 * uni(rng) - 1.0);
    }
    for (int i = 0; i < elements; ++i) {
      // R from 1 to 3000 kg/s (10% lossless), k_c from 1e3 to 1e8 N/m (10% none), m_c from
      // 0.1 to 100 g: from a soft, nearly free mass to the bridge's stiff high-band element.
      const double R = log_uniform(erng, 1.0, 3000.0) * (eirand(0, 9) == 0 ? 0.0 : 1.0);
      const double k = log_uniform(erng, 1e3, 1e8) * (eirand(0, 9) == 0 ? 0.0 : 1.0);
      const double m = log_uniform(erng, 1e-4, 0.1);
      pm::ModeCoeffs c;
      if (pm::design_bilinear_mode(m, R, k, fs, c) != pm::Status::ok) return false;
      if (ob->bank.set_element(i, eirand(0, ports - 1), c) != pm::Status::ok) return false;
    }
    ob->bank.prepare();
    sc.banks.push_back(std::move(ob));
  }

  const int n_strings = irand(0, kMaxFuzzStrings);
  for (int s = 0; s < n_strings; ++s) {
    pm::StringPhysics sp;
    sp.length_m = log_uniform(rng, 0.05, 2.0);
    sp.core_diameter_m = log_uniform(rng, 0.5e-3, 2e-3);
    sp.youngs_pa = uni(rng) < 0.3 ? 0.0 : 2e11;
    sp.b1 = uni(rng) < 0.2 ? 0.0 : log_uniform(rng, 0.05, 5.0);
    sp.b2 = uni(rng) < 0.2 ? 0.0 : log_uniform(rng, 1e-11, 1e-8);
    sp.max_modes = irand(4, 48);
    sp.tension_n = pm::string_tension_for_f0(sp, log_uniform(rng, 27.5, 4000.0));
    const int interior = irand(1, 2);
    auto os = std::make_unique<pmtest::OwnedString<T>>(pm::string_mode_count(sp, fs), interior, fs);
    double pos[2] = {0.02 + 0.96 * uni(rng), 0.02 + 0.96 * uni(rng)};
    if (pm::configure_cb_string(
            os->str, sp, std::span<const double>(pos, static_cast<std::size_t>(interior))) != pm::Status::ok)
      return false;
    sc.strings.push_back(std::move(os));
  }

  // Sub-stepped keys, from their own stream (the host draws as in a plain scene).
  std::mt19937_64 krng(seed ^ 0x9E3779B97F4A7C15ULL);
  std::uniform_real_distribution<double> kuni(0.0, 1.0);
  auto kirand = [&](int lo, int hi) { return std::uniform_int_distribution<int>(lo, hi)(krng); };
  int key_strings = 0;
  if (with_keys) {
    const int n_keys = kirand(1, kMaxFuzzKeys);
    for (int i = 0; i < n_keys; ++i) {
      const int note = kirand(36, 108);
      const int K = kirand(1, 8);
      const int unison = kirand(1, 3);
      const bool damped = kuni(krng) < 0.5;
      const double lambda = log_uniform(krng, 0.1, 1.0);
      auto k = std::make_unique<FuzzKey<T>>();
      if (!build_key(*k, note, K, unison, damped, lambda, fs)) return false;
      key_strings += k->strings();
      // Its bridge: a new one, or the previous key's (keys on one segment).
      k->bridge = i > 0 && kuni(krng) < 0.4 ? sc.keys.back()->bridge : static_cast<int>(sc.bridges.size());
      if (k->bridge == static_cast<int>(sc.bridges.size())) {
        // A board's driving point: mass 5 g to 1 kg, resistance 50 to 5000 kg/s (the plate
        // impedance, about 400 kg/s, ADR-0001 question 6, within a factor of 10), stiffness 1e4 to
        // 1e7 N/m; two ports (the two polarizations' rows of a two-axis bridge, or one shared).
        auto ob = std::make_unique<pmtest::OwnedBank<T>>(1, 2, fs);
        pm::ModeCoeffs c;
        if (pm::design_physical_mode(log_uniform(krng, 5e-3, 1.0), log_uniform(krng, 50.0, 5000.0),
                                     log_uniform(krng, 1e4, 1e7), fs, c) != pm::Status::ok)
          return false;
        ob->bank.set_mode(0, c);
        ob->bank.set_weight(0, 0, 1.0);
        ob->bank.set_weight(1, 0, 1.0);
        ob->bank.prepare();
        sc.bridges.push_back(std::move(ob));
      }
      sc.keys.push_back(std::move(k));
    }
  }
  const int n_bridges = static_cast<int>(sc.bridges.size());

  // Room for every bank and string port as a solver port, and for each host's ports; and for the
  // bridges' ports and the junctions that join them to the random banks (two per bridge).
  constexpr int kPortRoom = kMaxFuzzBanks * kMaxFuzzPorts + 2 * kMaxFuzzStrings;
  typename pm::Cluster<T>::Capacity cap{.banks = n_banks + n_bridges,
                                        .strings = std::max(1, n_strings + key_strings),
                                        .ports = kPortRoom + 4 * n_bridges,
                                        .junctions = 6 + 2 * n_bridges,
                                        .contacts = kMaxFuzzContacts,
                                        .terms = 32 + 4 * n_bridges,
                                        .host_ports = kPortRoom + 2 * n_bridges,
                                        .substep_groups = static_cast<int>(sc.keys.size())};
  sc.oc = std::make_unique<pmtest::OwnedCluster<T>>(cap, fs);
  pm::Cluster<T>& cl = sc.oc->cluster;
  for (auto& b : sc.banks) cl.add_bank(&b->bank);
  for (auto& b : sc.bridges) cl.add_bank(&b->bank);  // banks n_banks on
  for (int s = 0; s < n_strings; ++s) {
    const int host = uni(rng) < 0.2 ? -1 : irand(0, n_banks - 1);
    const int hport = host >= 0 ? irand(0, sc.banks[static_cast<std::size_t>(host)]->bank.ports() - 1) : 0;
    const double r = uni(rng);
    const double w = r < 0.5 ? 1.0 : (r < 0.75 ? std::sqrt(0.1) : 0.1 + 0.9 * uni(rng));
    cl.add_string(&sc.strings[static_cast<std::size_t>(s)]->str, host, hport, w);
  }
  // Each key's strings on its bridge: both polarizations on port 0 (the vertical at weight 1, the
  // horizontal at sqrt(0.1), as StringKey's on its board), or the horizontal on port 1 at a weight
  // of 0.1 to 1 (a two-axis bridge's horizontal row).
  for (auto& kp : sc.keys) {
    FuzzKey<T>& k = *kp;
    const int gi = cl.add_substep_group(&k.group);
    if (gi < 0) return false;
    const bool shared = kuni(krng) < 0.5;
    const double wh = shared ? std::sqrt(k.spec.horizontal_admittance_factor) : 0.1 + 0.9 * kuni(krng);
    for (int s = 0; s < k.strings(); ++s) {
      k.host_bank[s] = n_banks + k.bridge;
      k.host_port[s] = s % 2 == 0 || shared ? 0 : 1;
      k.weight[s] = s % 2 == 0 ? 1.0 : wh;
      k.outer[s] = cl.add_substep_string(gi, s, k.host_bank[s], k.host_port[s], k.weight[s]);
      if (k.outer[s] < 0) return false;
    }
  }
  // Solver ports: a random selection of bank and string ports.
  std::vector<int> sports;
  for (int b = 0; b < n_banks; ++b)
    for (int p = 0; p < sc.banks[static_cast<std::size_t>(b)]->bank.ports(); ++p)
      if (uni(rng) < 0.6) {
        const int id = cl.bank_port(b, p);
        if (id >= 0) sports.push_back(id);
      }
  for (int s = 0; s < n_strings; ++s)
    for (int p = 0; p < sc.strings[static_cast<std::size_t>(s)]->str.interior_ports(); ++p)
      if (uni(rng) < 0.7) {
        const int id = cl.string_port(s, p);
        if (id >= 0) sports.push_back(id);
      }
  auto pick = [&]() {
    return sports[static_cast<std::size_t>(irand(0, static_cast<int>(sports.size()) - 1))];
  };
  if (!sports.empty()) {
    const int n_j = irand(0, 4);
    for (int j = 0; j < n_j; ++j) {
      pm::Term row[2];
      int count = 1;
      row[0] = {pick(), uni(rng) < 0.5 ? 1.0 : 0.3 + 1.2 * uni(rng)};
      if (sports.size() > 1 && uni(rng) < 0.85) {
        int other = pick();
        for (int tries = 0; other == row[0].port && tries < 8; ++tries) other = pick();
        if (other != row[0].port) {
          row[1] = {other, -(uni(rng) < 0.5 ? 1.0 : 0.3 + 1.2 * uni(rng))};
          count = 2;
        }
      }
      const std::span<const pm::Term> terms(row, static_cast<std::size_t>(count));
      if (uni(rng) < 0.3)
        cl.add_rigid(terms);
      else
        cl.add_spring_damper(terms, log_uniform(rng, 10.0, 1e7),
                             uni(rng) < 0.3 ? 0.0 : log_uniform(rng, 1e-3, 1e3));
    }
    const int n_c = irand(0, kMaxFuzzContacts);
    for (int c = 0; c < n_c && sports.size() > 1; ++c) {
      const int a = pick();
      int b2 = pick();
      for (int tries = 0; b2 == a && tries < 8; ++tries) b2 = pick();
      if (b2 == a) break;
      const pm::Term row[2] = {{a, 1.0}, {b2, -1.0}};
      const pm::ContactLaw law = pm::ContactLaw::from_reference(
          log_uniform(rng, 1.0, 2000.0), 1e-3, 1.5 + 2.0 * uni(rng), uni(rng) < 0.3 ? 0.0 : uni(rng));
      const int id = cl.add_contact(row, law);
      if (id >= 0) cl.set_contact_compression(id, (uni(rng) - 0.7) * 1e-3);
    }
  }
  // Each bridge joined to the random banks by up to two junctions (the first rigid at times, or
  // spring-dampers), so the keys play into T4's topology. A junction adds the far side's impedance
  // to the bridge's (with a lever ratio's square), so the bridge stays at least as heavy and
  // resistive. At most one rigid row per bridge: it holds the bridge's mode, which no other rigid
  // row holds, so it is never redundant (the bridge's two ports move alike, and a second rigid row
  // could tie them to one far port twice: prepare() refuses that).
  for (int b = 0; b < n_bridges; ++b) {
    const int n_j = kirand(0, 2);
    for (int j = 0; j < n_j; ++j) {
      const int ob = kirand(0, n_banks - 1);
      const pm::Term row[2] = {
          {cl.bank_port(n_banks + b, kirand(0, 1)), 1.0},
          {cl.bank_port(ob, kirand(0, sc.banks[static_cast<std::size_t>(ob)]->bank.ports() - 1)),
           -(kuni(krng) < 0.5 ? 1.0 : 0.3 + 1.2 * kuni(krng))}};
      if (row[0].port < 0 || row[1].port < 0) return false;
      if (kuni(krng) < 0.3 && j == 0)
        cl.add_rigid(row);
      else
        cl.add_spring_damper(row, log_uniform(krng, 10.0, 1e7),
                             kuni(krng) < 0.3 ? 0.0 : log_uniform(krng, 1e-3, 1e3));
    }
  }
  // One damper per damped key, on its strings, through the host's commit hook (StringKey's).
  int n_dampers = 0;
  for (const auto& k : sc.keys) n_dampers += k->damped ? 1 : 0;
  if (n_dampers > 0) {
    sc.driver_arena =
        std::make_unique<pm::HeapArena>(pm::DamperDriver<T>::required_bytes(cap.strings, n_dampers));
    sc.driver = std::make_unique<pm::DamperDriver<T>>();
    if (sc.driver->init(*sc.driver_arena, cl, cap.strings, n_dampers) != pm::Status::ok) return false;
    int d = 0;
    for (auto& kp : sc.keys) {
      if (!kp->damped) continue;
      kp->damper = d++;
      for (int s = 0; s < kp->strings(); ++s)
        if (sc.driver->add_string(kp->damper, kp->outer[s], &kp->str[s], kp->c_full[s]) != pm::Status::ok)
          return false;
    }
    sc.driver->attach();
  }
  if (cl.prepare() != pm::Status::ok) return false;
  for (auto& kp : sc.keys)  // the hammers at rest, caught
    for (int i = 0; i < kp->unison; ++i)
      kp->fast.set_contact_compression(kp->con[i], -kp->spec.hammer.catch_distance_m);

  // Impulses: Poisson, about 10 per second, on any bank or string interior port.
  const int steps = static_cast<int>(duration_s * fs);
  const int n_in = 1 + std::poisson_distribution<int>(10.0 * duration_s)(rng);
  for (int i = 0; i < n_in; ++i) {
    typename Scene<T>::Input in{};
    in.step = i == 0 ? 0 : irand(0, steps - 1);
    in.to_string = n_strings > 0 && uni(rng) < 0.5;
    if (in.to_string) {
      in.owner = irand(0, n_strings - 1);
      in.port = irand(0, sc.strings[static_cast<std::size_t>(in.owner)]->str.interior_ports() - 1);
    } else {
      in.owner = irand(0, n_banks - 1);
      in.port = irand(0, sc.banks[static_cast<std::size_t>(in.owner)]->bank.ports() - 1);
    }
    in.effort = (uni(rng) < 0.5 ? -1.0 : 1.0) * log_uniform(rng, 1e-3, 1e2);
    sc.inputs.push_back(in);
  }

  // The keys' events: one to four strikes each (the first in the first 50 ms; some land while the
  // hammer is still on the strings), a damped key lifted at a strike or resting through it, then
  // released with a ramp staged at the control ticks (or held at a half-pedal value), lifted again
  // off the tick grid at times; and known efforts, about 8 per second per key.
  for (int ki = 0; ki < static_cast<int>(sc.keys.size()); ++ki) {
    const FuzzKey<T>& k = *sc.keys[static_cast<std::size_t>(ki)];
    const int n_strikes = kirand(1, 4);
    for (int j = 0; j < n_strikes; ++j) {
      KeyEvent e;
      e.key = ki;
      e.kind = KeyEvent::strike;
      e.step = j == 0 ? kirand(0, static_cast<int>(0.05 * fs)) : kirand(0, steps - 1);
      e.value = log_uniform(krng, 0.3, pm::HammerSpec::kMaxSpeedMps);
      for (double& o : e.off) o = 2.0 * kuni(krng);
      if (k.damped && kuni(krng) < 0.6) {  // B5: the lift at the note-on sample, before the throw
        KeyEvent l = e;
        l.kind = KeyEvent::lift;
        sc.key_events.push_back(l);
      }
      sc.key_events.push_back(e);
      if (kuni(krng) < 0.25) {  // a restrike 1-150 host samples later: often while in contact
        KeyEvent r = e;
        r.step = std::min(steps - 1, e.step + kirand(1, 150));
        r.value = log_uniform(krng, 0.3, pm::HammerSpec::kMaxSpeedMps);
        for (double& o : r.off) o = 2.0 * kuni(krng);
        sc.key_events.push_back(r);
      }
      if (!k.damped || kuni(krng) < 0.3) continue;
      // The release: a smoothstep ramp of 5-60 ms from 10-300 ms after the strike, or a half-pedal hold.
      const int release = e.step + static_cast<int>(log_uniform(krng, 0.01, 0.3) * fs);
      const bool half = kuni(krng) < 0.25;
      const double target = half ? 0.2 + 0.6 * kuni(krng) : 1.0;
      const int ramp = std::max(1, static_cast<int>(log_uniform(krng, 0.005, 0.06) * fs));
      for (int t = release; t <= release + ramp + pm::kControlPeriod && t < steps; t += pm::kControlPeriod) {
        const double x = std::clamp(static_cast<double>(t - release) / ramp, 0.0, 1.0);
        KeyEvent g;
        g.key = ki;
        g.kind = KeyEvent::engage;
        g.step = t;
        g.value = target * x * x * (3.0 - 2.0 * x);
        sc.key_events.push_back(g);
      }
      if (kuni(krng) < 0.3) {  // lifted again off the tick grid, during or after the release
        KeyEvent l;
        l.key = ki;
        l.kind = KeyEvent::lift;
        l.step = std::min(steps - 1, release + kirand(1, ramp + 400));
        sc.key_events.push_back(l);
      }
    }
    const int n_eff = std::poisson_distribution<int>(8.0 * duration_s)(krng);
    for (int j = 0; j < n_eff; ++j) {
      KeyEvent e;
      e.key = ki;
      e.step = kirand(0, steps - 1);
      const int what = kirand(0, 2);
      e.kind = what == 0 ? KeyEvent::fast_string_effort
                         : (what == 1 ? KeyEvent::hammer_effort : KeyEvent::host_string_effort);
      e.string = kirand(0, k.strings() - 1);
      e.port = kirand(0, k.str[e.string].interior_ports() - 1);
      e.value = (kuni(krng) < 0.5 ? -1.0 : 1.0) * log_uniform(krng, 1e-3, 30.0);
      sc.key_events.push_back(e);
    }
  }
  // In step order; at one step, as drawn (a lift before its strike).
  std::stable_sort(sc.key_events.begin(), sc.key_events.end(),
                   [](const KeyEvent& a, const KeyEvent& b) { return a.step < b.step; });
  return true;
}

/// Apply the key events of step k (sc.key_events from index *next on, in step order). Returns
/// whether a known effort was given (an impulse step: its input's rounding is forgiven as T4's
/// impulses' is); a strike's change of stored energy, set directly, goes to strike_work.
template <class T>
bool apply_key_events(Scene<T>& sc, int k, std::size_t& next, double fs, double& strike_work, FuzzStats& st) {
  pm::Cluster<T>& cl = sc.oc->cluster;
  bool effort = false;
  for (; next < sc.key_events.size() && sc.key_events[next].step == k; ++next) {
    const KeyEvent& e = sc.key_events[next];
    FuzzKey<T>& key = *sc.keys[static_cast<std::size_t>(e.key)];
    switch (e.kind) {
      case KeyEvent::strike: {
        bool in_contact = false;
        for (int i = 0; i < key.unison; ++i)
          in_contact = in_contact || key.fast.contact_state(key.con[i]).compression > 0.0;
        st.strikes_in_contact += in_contact ? 1u : 0u;
        const double eb = cl.energy();
        strike_key(key, e.value, e.off, fs);
        strike_work += cl.energy() - eb;
        ++st.strikes;
        break;
      }
      case KeyEvent::lift:
        if (sc.driver->lift_now(key.damper) != pm::Status::ok) ++st.lift_failures;
        break;
      case KeyEvent::engage:
        (void)sc.driver->set_engagement(key.damper, e.value);
        break;
      case KeyEvent::fast_string_effort:
        key.fast.external_string_effort(e.string, e.port, e.value);
        effort = true;
        break;
      case KeyEvent::hammer_effort:
        key.fast.external_bank_effort(0, 0, e.value);
        effort = true;
        break;
      case KeyEvent::host_string_effort:
        cl.external_string_effort(key.outer[e.string], e.port, e.value);
        effort = true;
        break;
    }
    st.known_efforts += e.kind >= KeyEvent::fast_string_effort ? 1u : 0u;
  }
  return effort;
}

template <class T>
void run_scene(Scene<T>& sc, double fs, double duration_s, FuzzStats& st, std::uint64_t seed) {
  pm::Cluster<T>& cl = sc.oc->cluster;
  const int steps = static_cast<int>(duration_s * fs);
  const double e0 = cl.energy();
  double w_in = 0.0;
  double gross_cum = 0.0;
  double prev_gross = 0.0;
  double input_rounding = 0.0;
  bool finite = true;
  double worst_ratio = 0.0;
  double worst_passivity = 0.0;
  for (const auto& b : sc.banks) {
    st.max_bank_ports = std::max(st.max_bank_ports, b->bank.ports());
    st.elements += b->bank.elements();
    if (b->bank.elements() > 0) ++st.banks_with_elements;
  }
  for (const auto& kp : sc.keys) {
    ++st.keys;
    st.damped_keys += kp->damped ? 1 : 0;
    st.k_seen |= 1u << kp->K;
  }
  std::size_t next_event = 0;
  for (int k = 0; k < steps && finite; ++k) {
    // The keys' events (none in a plain scene): a strike's energy, set directly, is input.
    double strike_work = 0.0;
    bool impulse = apply_key_events(sc, k, next_event, fs, strike_work, st);
    w_in += strike_work;
    for (const auto& in : sc.inputs) {
      if (in.step != k) continue;
      impulse = true;
      if (in.to_string)
        cl.external_string_effort(in.owner, in.port, in.effort);
      else
        cl.external_bank_effort(in.owner, in.port, in.effort);
    }
    const double eb = cl.energy();
    cl.template step<true>();
    const double ea = cl.energy();
    const pm::ClusterAudit& au = cl.last_audit();
    // A host update's parametric work (a damper's commit: none) is input too.
    w_in += au.ext_work + au.parametric_work;
    gross_cum += au.gross_work;
    if (!std::isfinite(ea) || !std::isfinite(au.ext_work)) {
      finite = false;
      break;
    }
    const double denom = step_scale(eb, ea, au, prev_gross);
    const double input = au.ext_work - au.dissipated + au.parametric_work;
    if (impulse) input_rounding += EnergyBound<T>::impulse_rounding((ea - eb) - input, denom);
    worst_ratio = std::fmax(worst_ratio, EnergyBound<T>::ratio(ea, e0, w_in, gross_cum, input_rounding));
    // Every booked dissipation (bank damping, dampers, contact laws, sleep) is >= 0 by
    // construction.
    if (au.dissipated < -1e-12 * denom) ++st.negative_dissipation_steps;
    st.worst_dissipation = std::fmin(st.worst_dissipation, au.dissipated / denom);
    bool all_converged = true;
    for (int c = 0; c < cl.contacts(); ++c) {
      const pm::ContactState& cst = cl.contact_state(c);
      all_converged = all_converged && cst.converged;
      st.contact_steps += cst.active ? 1u : 0u;
      // The state describes the final forces: outside the active set, F = 0 and converged.
      if (!cst.active && (cst.force != 0.0 || !cst.converged)) ++st.bad_contact_states;
    }
    // A key's step whose runs missed 5.4's tolerance, or whose inner solve fell back, counts as
    // a Newton failure (ADR-0002 6.5 item 6): its contacts are not converged.
    for (const auto& kp : sc.keys) {
      const pm::SubstepGroup<T>& g = kp->group;
      ++st.group_steps;
      st.group_active_steps += g.last_active() ? 1u : 0u;
      if (g.last_failed()) {
        all_converged = false;
        ++st.failed_group_steps;
      }
      st.max_runs = std::max(st.max_runs, g.last_runs());
      bool partial = false;
      for (int c = 0; c < kp->unison; ++c) {
        const int on = g.contact_substeps(c);
        partial = partial || (on > 0 && on < kp->K);
      }
      st.partial_contact_steps += partial ? 1u : 0u;
      bool engaged = false;
      for (int s = 0; s < g.strings(); ++s) engaged = engaged || g.dashpot_engaged(s);
      st.engaged_steps += engaged ? 1u : 0u;
    }
    if (!sc.keys.empty()) {
      const int solves = cl.substep_last_solves();
      st.max_solves = std::max(st.max_solves, solves);
      st.over_pmax_steps += solves > pm::SubstepGroup<T>::kMaxPasses ? 1u : 0u;
    }
    if (!all_converged) {
      ++st.unconverged_steps;
      if (!sc.keys.empty() && st.failed_seeds.size() < 16 &&
          (st.failed_seeds.empty() || st.failed_seeds.back() != seed))
        st.failed_seeds.push_back(seed);
    }
    if constexpr (sizeof(T) == sizeof(double)) {
      // Every contact's actual work, converged or not.
      worst_passivity = std::fmin(worst_passivity, au.contact_actual_dissipated_min / denom);
      // The per-step balance books each contact law's dissipation, so it also tests the
      // contact solve's residual: it is checked where the solve met its tolerance.
      if (all_converged) {
        const double err = std::fabs((ea - eb) - input) / denom;
        if (err > st.worst_balance_error) {
          st.worst_balance_error = err;
          st.worst_balance_seed = seed;
        }
      }
    }
    prev_gross = au.gross_work;
  }
  for (const auto& kp : sc.keys) st.damper_commits += kp->group.commits();
  ++st.scenes;
  st.newton_failures += cl.newton_failures();
  if (!finite) ++st.nonfinite;
  if (worst_ratio > 1.0) ++st.energy_violations;
  if (worst_ratio > st.worst_energy_ratio) {
    st.worst_energy_ratio = worst_ratio;
    st.worst_energy_seed = seed;
  }
  if (worst_passivity < -1e-9) ++st.passivity_violations;
  if (worst_passivity < st.worst_passivity) {
    st.worst_passivity = worst_passivity;
    st.worst_passivity_seed = seed;
  }
}

template <class T>
FuzzStats fuzz(int scenes, std::uint64_t seed0, double duration_s) {
  const double fs = 48000.0;
  FuzzStats st;
  for (int i = 0; i < scenes; ++i) {
    Scene<T> sc;
    if (!build_scene(sc, seed0 + static_cast<std::uint64_t>(i), fs, duration_s)) {
      ++st.rejected;
      continue;
    }
    run_scene(sc, fs, duration_s, st, seed0 + static_cast<std::uint64_t>(i));
  }
  return st;
}

/// The refused topologies T4 with sub-stepped keys allows in a run of n scenes: T4's fifth, and
/// one in a short run.
int key_max_rejected(int n) { return std::max(1, n / 5); }

/// The host rate of a scene with sub-stepped keys: 44.1, 48 (twice as likely) or 96 kHz.
double key_scene_rate(std::uint64_t seed) {
  constexpr double kRates[4] = {44100.0, 48000.0, 48000.0, 96000.0};
  return kRates[seed % 4];
}

/// T4 with sub-stepped keys: n scenes of duration_s from seed0 (the file comment).
template <class T>
FuzzStats fuzz_keys(int scenes, std::uint64_t seed0, double duration_s) {
  FuzzStats st;
  // A topology prepare() refuses (T4's random rigid rows can be redundant: the same port pinned
  // twice) gives way to the next seed, so that the count runs whatever the standard library's
  // distributions drew (they differ between libc++ and libstdc++); more refusals than
  // key_max_rejected allows end the run short.
  for (std::uint64_t seed = seed0; st.scenes < scenes && st.rejected <= key_max_rejected(scenes); ++seed) {
    const double fs = key_scene_rate(seed);
    Scene<T> sc;
    if (!build_scene(sc, seed, fs, duration_s, true)) {
      ++st.rejected;
      continue;
    }
    run_scene(sc, fs, duration_s, st, seed);
  }
  return st;
}

/// T4 with sub-stepped keys: its scene count for sample type T, a tenth of T4's.
template <class T>
int key_scene_count_for() {
  return std::max(1, scene_count_for<T>() / 10);
}

/// The checks both T4 cases make, of n scenes: whichever type gets the full count and whichever
/// the tenth depends on the configuration, so no check here depends on the type. At most a
/// fifth of the topologies may be refused (none in a run of fewer than five; T4 with sub-stepped
/// keys gives its own allowance, max_rejected), and from 50 scenes run up the fuzz must have
/// reached the generic kernels, the wide banks and the one-port elements.
void check_t4(const FuzzStats& st, int n, int max_rejected = -1) {
  CHECK(st.nonfinite == 0);
  CHECK(st.energy_violations == 0);
  CHECK(st.negative_dissipation_steps == 0);
  CHECK(st.bad_contact_states == 0);
  CHECK(st.rejected <= (max_rejected >= 0 ? max_rejected : n / 5));
  if (st.scenes >= 50) {
    CHECK(st.max_bank_ports > 4);                 // the generic kernels (P > 4) ran
    CHECK(st.max_bank_ports > kCommonFuzzPorts);  // and wide banks
    CHECK(st.banks_with_elements > 0);
  }
}

/// T4's checks on its scenes with sub-stepped keys, both types; from 20 scenes run up, that the
/// fuzz reached several K, damped and undamped keys, engaged dashpots and their commits, contacts
/// closing or opening inside a host step, and known efforts.
void check_t4_keys(const FuzzStats& st, int n) {
  check_t4(st, n, key_max_rejected(n));
  CHECK(st.scenes == n);  // the count ran: refused topologies gave way to further seeds
  CHECK(st.lift_failures == 0);
  CHECK(st.max_runs <= pm::SubstepGroup<double>::kMaxPasses);
  if (st.scenes >= 20) {
    CHECK(std::popcount(st.k_seen) >= 5);
    CHECK(st.damped_keys > 0);
    CHECK(st.keys > st.damped_keys);
    CHECK(st.partial_contact_steps > 0);
    CHECK(st.strikes_in_contact > 0);
    CHECK(st.engaged_steps > 0);
    CHECK(st.damper_commits > 0);
    CHECK(st.known_efforts > 0);
  }
}

}  // namespace

TEST_CASE("T4 stability fuzz, float", "[fuzz][T4]") {
  const int n = scene_count_for<float>();
  const FuzzStats st = fuzz<float>(n, 0x5eed0000ULL, 1.0);
  WARN("T4 float: " << st.scenes << " scenes run, " << st.rejected << " rejected topologies, " << st.nonfinite
                    << " non-finite, " << st.energy_violations << " energy violations, worst energy excess "
                    << st.worst_energy_ratio << " of the bound (seed " << st.worst_energy_seed << "), "
                    << st.contact_steps << " active contact steps, " << st.newton_failures
                    << " Newton failures, up to " << st.max_bank_ports << " ports per bank, " << st.elements
                    << " one-port elements on " << st.banks_with_elements << " banks");
  check_t4(st, n);
}

TEST_CASE("T4 stability fuzz, double with per-step balance and contact passivity", "[fuzz][T4]") {
  const int n = scene_count_for<double>();
  const FuzzStats st = fuzz<double>(n, 0xd0b1e000ULL, 1.0);
  WARN("T4 double: " << st.scenes << " scenes, " << st.rejected << " rejected, worst energy excess "
                     << st.worst_energy_ratio << " of the bound (seed " << st.worst_energy_seed
                     << "), worst per-step balance error (converged steps) " << st.worst_balance_error
                     << " (seed " << st.worst_balance_seed << "), worst contact passivity "
                     << st.worst_passivity << " (seed " << st.worst_passivity_seed << "), "
                     << st.unconverged_steps << " steps with an unconverged contact, " << st.newton_failures
                     << " Newton failures, " << st.contact_steps
                     << " active contact steps, worst dissipation " << st.worst_dissipation << ", up to "
                     << st.max_bank_ports << " ports per bank, " << st.elements << " one-port elements on "
                     << st.banks_with_elements << " banks");
  check_t4(st, n);
  CHECK(st.worst_balance_error < 1e-9);
  CHECK(st.passivity_violations == 0);
}

namespace {

std::string failed_list(const FuzzStats& st) {
  std::string r;
  for (const std::uint64_t s : st.failed_seeds)
    r += (r.empty() ? "; unconverged in seeds " : ", ") + std::to_string(s);
  return r;
}

std::string key_summary(const FuzzStats& st) {
  return std::to_string(st.keys) + " keys (" + std::to_string(st.damped_keys) + " damped; K seen mask " +
         std::to_string(st.k_seen) + "), " + std::to_string(st.strikes) + " strikes (" +
         std::to_string(st.strikes_in_contact) + " in contact), " + std::to_string(st.known_efforts) +
         " known efforts, " + std::to_string(st.group_steps) + " key-steps (" +
         std::to_string(st.group_active_steps) + " running, " + std::to_string(st.partial_contact_steps) +
         " with a contact closing or opening inside the step, " + std::to_string(st.engaged_steps) +
         " with a dashpot engaged), " + std::to_string(st.damper_commits) + " dashpot commits, " +
         std::to_string(st.failed_group_steps) + " failed key-steps, at most " + std::to_string(st.max_runs) +
         " runs and " + std::to_string(st.max_solves) + " host solves (" +
         std::to_string(st.over_pmax_steps) + " steps over P_max)" + failed_list(st);
}

}  // namespace

TEST_CASE("T4 stability fuzz with sub-stepped keys in double", "[fuzz][T4][substep]") {
  const int n = key_scene_count_for<double>();
  const FuzzStats st = fuzz_keys<double>(n, 0x5ab5e000ULL, 0.5);
  WARN("T4 double with sub-stepped keys: "
       << st.scenes << " scenes, " << st.rejected << " rejected, worst energy excess "
       << st.worst_energy_ratio << " of the bound (seed " << st.worst_energy_seed
       << "), worst per-step balance error " << st.worst_balance_error << " (seed " << st.worst_balance_seed
       << "), worst contact passivity " << st.worst_passivity << " (seed " << st.worst_passivity_seed << "), "
       << st.unconverged_steps << " steps with an unconverged contact, " << st.newton_failures
       << " Newton failures; " << key_summary(st));
  check_t4_keys(st, n);
  CHECK(st.unconverged_steps == 0);
  CHECK(st.newton_failures == 0);
  CHECK(st.failed_group_steps == 0);
  CHECK(st.worst_balance_error < 1e-9);
  CHECK(st.passivity_violations == 0);
}

TEST_CASE("T4 stability fuzz with sub-stepped keys in float", "[fuzz][T4][substep]") {
  const int n = key_scene_count_for<float>();
  const FuzzStats st = fuzz_keys<float>(n, 0xf1ab5000ULL, 0.5);
  WARN("T4 float with sub-stepped keys: " << st.scenes << " scenes, " << st.rejected
                                          << " rejected, worst energy excess " << st.worst_energy_ratio
                                          << " of the bound (seed " << st.worst_energy_seed << "), "
                                          << st.newton_failures << " Newton failures; " << key_summary(st));
  check_t4_keys(st, n);
}

// Debug helper (hidden): PM_FUZZ_SEED=<n> [PM_FUZZ_DOUBLE=1] test_fuzz "[.debug]"
template <class T>
static void trace_seed(std::uint64_t seed) {
  const double fs = 48000.0;
  Scene<T> sc;
  REQUIRE(build_scene(sc, seed, fs, 1.0));
  pm::Cluster<T>& cl = sc.oc->cluster;
  WARN("banks " << sc.banks.size() << " strings " << sc.strings.size() << " contacts " << cl.contacts());
  WARN("scene topology: " << cl.describe());
  for (std::size_t b = 0; b < sc.banks.size(); ++b)
    WARN("bank " << b << ": modes " << sc.banks[b]->bank.modes() << " ports " << sc.banks[b]->bank.ports()
                 << " Y0(0,0) " << sc.banks[b]->bank.Y0(0, 0));
  int unconv = 0;
  auto replay = [&](int k) {
    for (int c = 0; c < cl.contacts(); ++c) {
      const auto& st = cl.contact_state(c);
      if (st.converged || unconv >= 3) continue;
      ++unconv;
      WARN("unconverged at step " << k << ": d0 " << st.start_compression << " ddf " << st.free_increment
                                  << " hTb " << st.half_T_b << " warm " << st.warm_start);
      const pm::ContactSolve sol =
          pm::solve_contact(cl.contact_law(c), st.start_compression, st.free_increment, st.half_T_b, 1.0 / fs,
                            st.warm_start, 200);
      WARN("  replay with 200 iterations (others' final forces): converged "
           << sol.converged << " after " << sol.iterations << " F " << sol.force << " (applied " << st.force
           << ")");
    }
  };
  const double e0 = cl.energy();
  double w_in = 0.0, gross_cum = 0.0, worst = 0.0, prev_g = 0.0, input_rounding = 0.0;
  int printed = 0;
  for (int k = 0; k < 48000 && printed < 8; ++k) {
    bool impulse = false;
    for (const auto& in : sc.inputs) {
      if (in.step != k) continue;
      impulse = true;
      if (in.to_string)
        cl.external_string_effort(in.owner, in.port, in.effort);
      else
        cl.external_bank_effort(in.owner, in.port, in.effort);
    }
    const double eb = cl.energy();
    cl.template step<true>();
    const double ea = cl.energy();
    const auto& au = cl.last_audit();
    replay(k);
    w_in += au.ext_work;
    gross_cum += au.gross_work;
    const double denom = step_scale(eb, ea, au, prev_g);
    if (impulse)
      input_rounding += EnergyBound<T>::impulse_rounding((ea - eb) - (au.ext_work - au.dissipated), denom);
    const double ratio = EnergyBound<T>::ratio(ea, e0, w_in, gross_cum, input_rounding);
    bool conv = true;
    for (int c = 0; c < cl.contacts(); ++c) conv = conv && cl.contact_state(c).converged;
    const double berr = std::fabs((ea - eb) - (au.ext_work - au.dissipated)) / denom;
    prev_g = au.gross_work;
    if ((conv && berr > 1e-9) || au.contact_actual_dissipated_min < -1e-9 * denom) {
      ++printed;
      if (printed == 1) {
        for (std::size_t b = 0; b < sc.banks.size(); ++b)
          WARN("  bank " << b << " E " << sc.banks[b]->bank.energy());
        for (std::size_t i = 0; i < sc.strings.size(); ++i) {
          const auto& st = sc.strings[i]->str;
          const double coupling = st.v_b() * st.bank().flow_end(st.beta_port());
          WARN("  string " << i << " reaction " << cl.string_reaction(static_cast<int>(i)) << " v_b "
                           << st.v_b() << " host port flow " << sc.banks[0]->bank.flow_end(0));
          WARN("  string " << i << " E " << st.energy() << " = modes " << st.bank().energy() << " + vb*P "
                           << coupling << " + Mbb " << 0.5 * st.boundary_mass() * st.v_b() * st.v_b()
                           << " + Kbb " << 0.5 * st.boundary_stiffness() * st.u_b() * st.u_b() << "  (u_b "
                           << st.u_b() << " v_b " << st.v_b() << ")");
        }
      }
      std::string cs2;
      for (int c = 0; c < cl.contacts(); ++c) {
        const auto& st = cl.contact_state(c);
        cs2 += " [F=" + std::to_string(st.force) + " d=" + std::to_string(st.compression) +
               " act=" + std::to_string(st.active) + " it=" + std::to_string(st.iterations) + "]";
      }
      WARN("balance step " << k << ": rel " << berr << " E " << eb << " -> " << ea << " ext " << au.ext_work
                           << " diss " << au.dissipated << " cdiss " << au.contact_dissipated << " actual "
                           << au.contact_actual_dissipated << " (min " << au.contact_actual_dissipated_min
                           << ") constraint " << au.constraint_work << " gross " << au.gross_work
                           << " prediction " << au.prediction_error << cs2);
    }
    if (ratio > 2.0 * worst && ratio > 0.1) {
      worst = ratio;
      ++printed;
      std::string cs;
      for (int c = 0; c < cl.contacts(); ++c) {
        const auto& st = cl.contact_state(c);
        cs += " [F=" + std::to_string(st.force) + " d=" + std::to_string(st.compression) +
              " act=" + std::to_string(st.active) + " it=" + std::to_string(st.iterations) + "]";
      }
      for (int c = 0; c < cl.contacts(); ++c) {
        const auto& st = cl.contact_state(c);
        if (st.converged) continue;
        WARN("  unconverged contact " << c << ": d0 " << st.start_compression << " ddf " << st.free_increment
                                      << " hTb " << st.half_T_b << " warm " << st.warm_start);
      }
      WARN("step " << k << ": E " << eb << " -> " << ea << " ext " << au.ext_work << " W_in " << w_in
                   << " gross " << au.gross_work << " diss " << au.dissipated << " cdiss "
                   << au.contact_dissipated << " constraint " << au.constraint_work << " excess " << ratio
                   << " of the bound" << cs);
    }
  }
}

TEST_CASE("fuzz single seed trace", "[.debug]") {
  const char* seed_env = env_value("PM_FUZZ_SEED");
  REQUIRE(seed_env != nullptr);
  const std::uint64_t seed = std::strtoull(seed_env, nullptr, 0);
  if (env_value("PM_FUZZ_DOUBLE") != nullptr)
    trace_seed<double>(seed);
  else
    trace_seed<float>(seed);
}

// Debug helper (hidden): PM_FUZZ_KEY_SEED=<n> [PM_FUZZ_DOUBLE=1] test_fuzz "[.debugkeys]": a scene of
// T4 with sub-stepped keys, its keys and every key-step counted as a Newton failure.
template <class T>
static void trace_key_seed(std::uint64_t seed) {
  const double fs = key_scene_rate(seed);
  Scene<T> sc;
  REQUIRE(build_scene(sc, seed, fs, 0.5, true));
  pm::Cluster<T>& cl = sc.oc->cluster;
  WARN("fs " << fs << ", banks " << sc.banks.size() << ", host-rate strings " << sc.strings.size()
             << ", host contacts " << cl.contacts() << ", keys " << sc.keys.size());
  for (std::size_t b = 0; b < sc.banks.size(); ++b)
    WARN("bank " << b << ": modes " << sc.banks[b]->bank.modes() << ", ports " << sc.banks[b]->bank.ports()
                 << ", mass(0) " << sc.banks[b]->bank.mass(0) << ", Y0(0,0) " << sc.banks[b]->bank.Y0(0, 0));
  for (std::size_t i = 0; i < sc.keys.size(); ++i) {
    const FuzzKey<T>& k = *sc.keys[i];
    WARN("key " << i << ": K " << k.K << ", unison " << k.unison << ", damped " << k.damped << ", note "
                << k.spec.midi_note << ", lambda " << k.spec.hammer.felt_lambda_s_m << ", hammer "
                << k.spec.hammer.mass_kg << " kg, strings " << k.strings() << " on (bank, port, weight) ("
                << k.host_bank[0] << ", " << k.host_port[0] << ", " << k.weight[0] << ") (" << k.host_bank[1]
                << ", " << k.host_port[1] << ", " << k.weight[1] << ") ...");
  }
  for (const KeyEvent& e : sc.key_events)
    if (e.kind == KeyEvent::strike)
      WARN("strike: key " << e.key << " at " << e.step << ", " << e.value << " m/s");
  std::size_t next = 0;
  FuzzStats st;
  int printed = 0;
  for (int k = 0; k < static_cast<int>(0.5 * fs) && printed < 12; ++k) {
    double sw = 0.0;
    (void)apply_key_events(sc, k, next, fs, sw, st);
    for (const auto& in : sc.inputs) {
      if (in.step != k) continue;
      if (in.to_string)
        cl.external_string_effort(in.owner, in.port, in.effort);
      else
        cl.external_bank_effort(in.owner, in.port, in.effort);
    }
    cl.template step<true>();
    for (int c = 0; c < cl.contacts(); ++c)
      if (!cl.contact_state(c).converged) {
        ++printed;
        const pm::ContactState& cst = cl.contact_state(c);
        const pm::ContactSolve sol =
            pm::solve_contact(cl.contact_law(c), cst.start_compression, cst.free_increment, cst.half_T_b,
                              1.0 / fs, cst.warm_start, 200);
        WARN("step " << k << ": host contact " << c << " unconverged after " << cst.iterations
                     << " iterations: d0 " << cst.start_compression << " ddf " << cst.free_increment
                     << " hTb " << cst.half_T_b << " warm " << cst.warm_start << " F " << cst.force
                     << "; replayed with 200 iterations: converged " << sol.converged << " after "
                     << sol.iterations << ", F " << sol.force << "; host solves "
                     << cl.substep_last_solves());
      }
    for (std::size_t i = 0; i < sc.keys.size(); ++i) {
      const pm::SubstepGroup<T>& g = sc.keys[i]->group;
      if (!g.last_failed()) continue;
      ++printed;
      std::string cs;
      for (int c = 0; c < sc.keys[i]->unison; ++c)
        cs += " [d " + std::to_string(sc.keys[i]->fast.contact_state(sc.keys[i]->con[c]).compression) +
              " F " + std::to_string(g.mean_force(c)) + " on " + std::to_string(g.contact_substeps(c)) + "]";
      // The laws at the motion judged (test_substep_review's judge), and each string's held flows.
      const pm::Cluster<T>& f = *g.fast();
      double worst = 0.0;
      for (int c = 0; c < f.contacts(); ++c) {
        const pm::SubstepContact& rc = g.run_contact(c);
        double off0 = 0.0;
        for (int j = 0; j < g.substeps(); ++j) {
          double off1 = 0.0;
          for (int t = 0; t < rc.n_str; ++t) {
            const pm::SubstepString<T>& ss = g.string(rc.str[t]);
            off1 = pm::fmadd(rc.coeff[t] * (ss.vjudged - ss.vrun), ss.Y[rc.port[t]][j + 1], off1);
          }
          const double d0 = rc.xs[j] + off0;
          const double d1 = rc.xe[j] + off1;
          pm::ContactLaw::Eval ev;
          if (d0 > 0.0 || d1 > 0.0) ev = f.contact_law(c).eval(d0, d1, 1.0 / f.fs());
          const double xs = std::fabs(d0) + std::fabs(d1 - d0) + std::fabs(off0) + std::fabs(off1);
          const double tol = pm::fmadd(1e-9, std::fmax(std::fabs(rc.F[j]), pm::kContactTinyForce),
                                       8.0 * pm::kContactEps * ev.dphi * xs);
          worst = std::max(worst, std::fabs(rc.F[j] - ev.phi) / tol);
          off0 = off1;
        }
      }
      std::string vs;
      for (int s = 0; s < g.strings(); ++s)
        vs += " (" + std::to_string(g.string(s).vrun) + " -> " + std::to_string(g.string(s).vjudged) + ")";
      WARN("step " << k << ": key " << i << " failed, runs " << g.last_runs() << ", host solves "
                   << cl.substep_last_solves() << ", hammer v " << sc.keys[i]->hammer.velocity(0)
                   << ", worst |F - Phi| / tol " << worst << cs << "; vrun -> vjudged" << vs);
    }
  }
}

TEST_CASE("fuzz key scene trace", "[.debugkeys]") {
  const char* seed_env = env_value("PM_FUZZ_KEY_SEED");
  REQUIRE(seed_env != nullptr);
  const std::uint64_t seed = std::strtoull(seed_env, nullptr, 0);
  if (env_value("PM_FUZZ_DOUBLE") != nullptr)
    trace_key_seed<double>(seed);
  else
    trace_key_seed<float>(seed);
}
