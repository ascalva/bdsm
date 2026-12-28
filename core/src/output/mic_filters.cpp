// -- Output / MicFilters: how the forces become sound, step by step -----------------------------------------
// OBJECT:    the memory of MicFilters, its tables' owners, who does what in which step of a round, and the
//            work itself: forces onto points and patterns, transforms, products, the way back, the fades.
// INVARIANT: a unit writes only what no other unit of its step reads or writes, and reads only what the steps
//            before it have left. Every sum has one order, whatever the width of the vectors and however the
//            work is cut.
// ENFORCED:  test: test_mic_filters.cpp, and test_mic_filters_threads.cpp under ThreadSanitizer.
// SEE:       mic_filters.hpp (the overview, the names); mic_plan.hpp (what the layers' lengths mean).
//
// The numbers of a layer, for one block. Its input is complete after `end` ticks, E = 64 end samples. With N,
// H and G its size, hop and guard, s its start:
//
//   input      samples E - N .. E - 1
//   way back   N samples, of which H + G .. 2 H + G - 1 are right
//   output     samples E - H - G + s .. E - G + s - 1
//
// (Sample i of the way back belongs to sample E - N + i of the input, and what it holds of part 0 comes s
// later.) The block's rounds are the H / 64 after the one that begins at E, so the last of them begins at
// sample E + H; the plan's s >= 2 H + G puts the output at E + H or later. The first layer's only round
// begins at E, and so does its output.
//
// How the forces come. The sums over the inputs of a point want each input's samples side by side. A piano
// that goes in blocks has its forces so and puts them in so; one that goes sample by sample has all inputs of
// a sample side by side. A tick is kept as its first forces came (by_input_), so that neither has to turn
// them, and what lies sample by sample is turned round by the units of the round's first step.
//
// Where the forces lie. Each group of eight patterns has a ring of ticks, and every tick is stored twice, a
// ring's length apart: so any stretch no longer than the ring lies in one piece, and the transforms can read
// it where it is. A ring holds the longest block that uses it and the ticks that arrive while that block's
// transforms wait their turn.
//
// The store of sound. Several layers write to the same samples of it, so each has a step of its own for that:
// layer 3 the round's step 0, layer 2 step 1, layer 1 step 2, and the first layer step 3, which is the last.
// Within the step each microphone's samples are one unit's.
//
// What the work costs. The course of a layer, who does what in which step, is chosen from estimates. They
// were measured on one performance core of an M2 Pro on 25 December 2026 (bench_microphones.cpp, and
// ADR-0007's evidence), and need not be right for another machine: they only say how finely the work is cut.

#include "bdsm/output/mic_filters.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <type_traits>

#include "bdsm/fp.hpp"
#include "bdsm/simd/simd.hpp"

namespace bdsm::output {

// ===========================================================================================================
// The kernels
// ===========================================================================================================

namespace {

using Vec = simd::vec<double, simd::chunk_width<double, kMicLanes>()>;  ///< some of a group's lanes
constexpr int kWidth = Vec::width;                                      ///< how many
constexpr int kVecs = kMicLanes / kWidth;                               ///< vectors in eight lanes
constexpr std::ptrdiff_t kBin = 2 * kMicLanes;  ///< numbers of a group's bin: real parts, imaginary parts

/// n / d, rounded up.
constexpr int up(int n, int d) noexcept { return (n + d - 1) / d; }

/// Where share i begins when n things are shared among `of` (i = of: the end of the last).
constexpr int share(int n, int i, int of) noexcept {
  return static_cast<int>(static_cast<std::int64_t>(n) * i / of);
}

/// A sum of complex products for eight patterns side by side. The four kinds of real products have a sum
/// each: a processor begins the next addition to a sum only when the last one is done, but it can keep many
/// of them going at a time.
struct Products {
  Vec real_real[kVecs], imag_imag[kVecs], real_imag[kVecs], imag_real[kVecs];

  /// Nothing yet.
  BDSM_ALWAYS_INLINE Products() noexcept BDSM_NONBLOCKING {
    BDSM_SIMD_UNROLL
    for (int j = 0; j < kVecs; ++j) real_real[j] = imag_imag[j] = real_imag[j] = imag_real[j] = Vec::zero();
  }
  /// h x for `groups` groups that follow each other, which hold eight real parts and then eight imaginary
  /// ones.
  BDSM_ALWAYS_INLINE void add(const double* BDSM_RESTRICT h, const double* BDSM_RESTRICT x,
                              std::ptrdiff_t groups) noexcept BDSM_NONBLOCKING {
    for (std::ptrdiff_t g = 0; g < groups; ++g, h += kBin, x += kBin) {
      BDSM_SIMD_UNROLL
      for (int j = 0; j < kVecs; ++j) {
        const Vec h_real = Vec::load(h + j * kWidth), h_imag = Vec::load(h + kMicLanes + j * kWidth);
        const Vec x_real = Vec::load(x + j * kWidth), x_imag = Vec::load(x + kMicLanes + j * kWidth);
        real_real[j] = fmadd(h_real, x_real, real_real[j]);
        imag_imag[j] = fmadd(h_imag, x_imag, imag_imag[j]);
        real_imag[j] = fmadd(h_real, x_imag, real_imag[j]);
        imag_real[j] = fmadd(h_imag, x_real, imag_real[j]);
      }
    }
  }
  /// The sum over the eight lanes, neighbors first: its real part.
  [[nodiscard]] BDSM_ALWAYS_INLINE double real() const noexcept BDSM_NONBLOCKING {
    Vec v[kVecs];
    for (int j = 0; j < kVecs; ++j) v[j] = sub(real_real[j], imag_imag[j]);
    return simd::reduce_tree(v);
  }
  /// And its imaginary part.
  [[nodiscard]] BDSM_ALWAYS_INLINE double imag() const noexcept BDSM_NONBLOCKING {
    Vec v[kVecs];
    for (int j = 0; j < kVecs; ++j) v[j] = simd::add(real_imag[j], imag_real[j]);
    return simd::reduce_tree(v);
  }
};

constexpr int kSamplesAtOnce = 4;  ///< of eight patterns' forces: as many sums as the registers hold

/// What eight patterns of a run get in four samples: f[i][l] = sum over the run's points p, in their order,
/// of the force on p in sample i times weights[p][l]. That force is at from[p * next_point + i *
/// next_sample].
BDSM_ALWAYS_INLINE void eight_patterns(const double* BDSM_RESTRICT from, std::ptrdiff_t next_point,
                                       std::ptrdiff_t next_sample, const double* BDSM_RESTRICT weights,
                                       int points,
                                       double (&f)[kSamplesAtOnce][kMicLanes]) noexcept BDSM_NONBLOCKING {
  Vec sum[kSamplesAtOnce][kVecs];
  for (auto& sample : sum)
    for (Vec& v : sample) v = Vec::zero();
  for (int p = 0; p < points; ++p, from += next_point, weights += kMicLanes) {
    Vec weight[kVecs];
    BDSM_SIMD_UNROLL
    for (int j = 0; j < kVecs; ++j) weight[j] = Vec::load(weights + j * kWidth);
    BDSM_SIMD_UNROLL
    for (int i = 0; i < kSamplesAtOnce; ++i) {
      const Vec force = Vec::broadcast(from[i * next_sample]);
      BDSM_SIMD_UNROLL
      for (int j = 0; j < kVecs; ++j) sum[i][j] = fmadd(force, weight[j], sum[i][j]);
    }
  }
  for (int i = 0; i < kSamplesAtOnce; ++i)
    for (int j = 0; j < kVecs; ++j) store(f[i] + j * kWidth, sum[i][j]);
}

}  // namespace

// ===========================================================================================================
// Plan time: what is refused, and how much memory it takes
// ===========================================================================================================

namespace {

constexpr int kMostSamples = 1 << 20;  ///< of a delay or a block: more is a slip and not a wish

/// How many patterns a spec has: the columns of Spec::pattern.
std::size_t patterns_of(const MicFilters::Spec& s) noexcept {
  return static_cast<std::size_t>(s.plan->layer(0).patterns);
}

/// Whether pattern q moves a point of run r.
bool moves(const MicFilters::Spec& s, std::size_t q, std::size_t r) noexcept {
  for (int p = s.run[r]; p < s.run[r + 1]; ++p)
    if (s.pattern[static_cast<std::size_t>(p) * patterns_of(s) + q] != 0.0) return true;
  return false;
}

/// The run whose points pattern q moves; the first one for a pattern that moves none.
std::size_t run_of(const MicFilters::Spec& s, std::size_t q) noexcept {
  for (std::size_t r = 0; r + 1 < s.run.size(); ++r)
    if (moves(s, q, r)) return r;
  return 0;
}

/// The run that point p lies in.
std::size_t run_with(const MicFilters::Spec& s, int p) noexcept {
  std::size_t r = 0;
  while (p >= s.run[r + 1]) ++r;
  return r;
}

/// The run whose points input i pushes; the first one for an input that pushes none.
std::size_t run_pushed(const MicFilters::Spec& s, int i) noexcept {
  if (s.point.empty()) return run_with(s, i);
  for (std::size_t k = 4 * static_cast<std::size_t>(i); k < 4 * static_cast<std::size_t>(i + 1); ++k)
    if (s.point_weight[k] != 0.0) return run_with(s, s.point[k]);
  return 0;
}

/// The runs follow each other from the first point to the last.
const char* invalid_runs(const MicFilters::Spec& s) noexcept {
  if (s.inputs < 1) return "inputs";
  if (s.points < 1) return "points";
  if (s.run.size() < 2 || s.run.front() != 0 || s.run.back() != s.points) return "run";
  for (std::size_t r = 0; r + 1 < s.run.size(); ++r)
    if (s.run[r] >= s.run[r + 1]) return "run";
  return nullptr;
}

/// The strings' ends: each pushes points that there are, all in one run, or, without a list, there are as
/// many as points.
const char* invalid_inputs(const MicFilters::Spec& s) noexcept {
  if (s.point.empty()) return s.inputs == s.points ? nullptr : "inputs";
  if (s.point.size() != 4 * static_cast<std::size_t>(s.inputs)) return "point";
  if (s.point_weight.size() != s.point.size()) return "point_weight";
  for (const int p : s.point)
    if (p < 0 || p >= s.points) return "point";
  for (int i = 0; i < s.inputs; ++i)
    for (std::size_t k = 4 * static_cast<std::size_t>(i); k < 4 * static_cast<std::size_t>(i + 1); ++k)
      if (s.point_weight[k] != 0.0 && run_with(s, s.point[k]) != run_pushed(s, i)) return "point";
  return nullptr;
}

/// No pattern reaches over the runs' borders.
const char* invalid_patterns(const MicFilters::Spec& s) noexcept {
  if (s.pattern.size() != static_cast<std::size_t>(s.points) * patterns_of(s)) return "pattern";
  for (std::size_t q = 0; q < patterns_of(s); ++q) {
    int runs = 0;
    for (std::size_t r = 0; r + 1 < s.run.size(); ++r) runs += moves(s, q, r) ? 1 : 0;
    if (runs > 1) return "pattern";
  }
  return nullptr;
}

}  // namespace

/// The counts first, because the arrays' checks rely on them.
const char* MicFilters::invalid_field(const Spec& s) noexcept {
  if (s.plan == nullptr || !s.plan->ready()) return "plan";
  if (s.mics < 1 || s.mics > kMostMics) return "mics";
  if (s.tables <= s.mics || s.tables > kMostTables) return "tables";
  if (s.most_delay < 0 || s.most_delay > kMostSamples) return "most_delay";
  if (s.most_block < 1 || s.most_block > kMostSamples) return "most_block";
  if (!(s.longest_unit_us > 0.0)) return "longest_unit_us";
  if (const char* const field = invalid_runs(s)) return field;
  if (const char* const field = invalid_inputs(s)) return field;
  return invalid_patterns(s);
}

// ===========================================================================================================
// Plan time: who does what in which step
// ===========================================================================================================

namespace {

// What the work takes on the machine of the file's overview: one thread, four microphones, and everything
// where it is while somebody plays [ns].
constexpr double kPointNs = 0.063;  ///< the force on one point in one sample, for one pattern
constexpr double kEndNs = 0.38;     ///< a string's end in one sample, onto its points
constexpr double kRingNs = 11.0;    ///< eight patterns of one sample into their ring, which has to be fetched
constexpr double kAddNs = 1.4;      ///< one sample of a microphone into the store

/// ... and what depends on how much of a layer the caches hold, for blocks of fewer than `below` samples.
struct Costs {
  int below;
  double pass;     ///< a pass of fours of a transform, for each sample of eight signals
  double bin;      ///< a bin of eight patterns from the transform to its place among the spectra
  double product;  ///< its product with one table
};
constexpr std::array<Costs, 3> kCosts{
    {{512, 1.8, 4.5, 2.8}, {4096, 2.0, 11.0, 3.9}, {1 << 30, 2.8, 16.0, 4.7}}};

/// Those for a layer.
constexpr const Costs& costs(const MicLayer& cut) noexcept {
  std::size_t i = 0;
  while (cut.size >= kCosts[i].below) ++i;
  return kCosts[i];
}

constexpr int kQuarters = 4;    ///< into so many parts of the tick a run's share of the first step is cut
constexpr int kMostUnits = 64;  ///< of one layer

/// Sets of voices that share a way back: two voices for each microphone.
int sets_for(const MicFilters::Spec& s) noexcept { return up(2 * s.mics, kMicLanes); }

/// What the products of one bin of one part take in a layer, with one microphone that moves and so has two
/// tables.
double bin_ns(const MicFilters::Spec& s, const MicLayer& cut) noexcept {
  return costs(cut).product * cut.groups * (s.mics + 1);
}

/// What all products of a layer take for one block.
double products_ns(const MicFilters::Spec& s, const MicLayer& cut) noexcept {
  return bin_ns(s, cut) * cut.before[static_cast<std::size_t>(cut.parts)];
}

/// What the first step takes for one run.
double run_ns(const MicFilters::Spec& s, std::size_t r) noexcept {
  int inputs = 0, patterns = 0;
  for (int i = 0; i < s.inputs && !s.point.empty(); ++i) inputs += run_pushed(s, i) == r ? 1 : 0;
  for (std::size_t q = 0; q < patterns_of(s); ++q) patterns += run_of(s, q) == r ? 1 : 0;
  const int points = s.run[r + 1] - s.run[r], filled_up = up(patterns, kMicLanes) * kMicLanes;
  return s.plan->tick() * (kEndNs * inputs + kPointNs * points * filled_up);
}

/// The pieces of the first step, every run in quarters of the tick and one run after the other, to `units`
/// units, each with its share by what they take: op(unit, first piece, end, ns) for each unit.
template <class Op>
void each_share(const MicFilters::Spec& s, int units, Op&& op) noexcept {
  const int pieces = kQuarters * static_cast<int>(s.run.size() - 1);
  double all = 0.0, so_far = 0.0;
  for (std::size_t r = 0; r + 1 < s.run.size(); ++r) all += run_ns(s, r);
  for (int unit = 0, n = 0; unit < units; ++unit) {
    const int first = n;
    const double before = so_far;
    // A piece goes to the unit in whose share its middle lies.
    for (; n < pieces; ++n) {
      const double its = run_ns(s, static_cast<std::size_t>(n / kQuarters)) / kQuarters;
      if (unit + 1 < units && (so_far + 0.5 * its) * units >= all * (unit + 1)) break;
      so_far += its;
    }
    op(unit, first, n, so_far - before);
  }
}

/// The longest of these shares.
double longest_share(const MicFilters::Spec& s, int units) noexcept {
  double most = 0.0;
  each_share(s, units, [&most](int, int, int, double ns) noexcept { most = std::max(most, ns); });
  return most;
}

/// What each step of a transform of `cut.size` samples takes, there (`back` false) or back. Returns how many
/// steps it has.
int transform_ns(const MicLayer& cut, bool back, double* ns) noexcept {
  const double pass = cut.size * costs(cut).pass;
  int n = 0;
  if (back) ns[n++] = pass;                                   // the halves together
  for (int h = cut.size / 2; h > 1; h /= h % 4 == 0 ? 4 : 2)  // a pass of pairs is half a pass of fours
    ns[n++] = h % 4 == 0 ? pass : 0.5 * pass;
  ns[n++] = back ? 0.6 * pass : costs(cut).bin * cut.most_bins();  // the copy, or the halves apart
  return n;
}

/// Calls op(c, first, end) for `stretches` stretches of a layer's bins, one after the other, each with its
/// share of the products to the nearest bin: bin k costs one for each part that has it, so the low bins cost
/// most. The last stretch ends with the last bin, because fewer than all products come before any bin.
template <class Op>
void each_stretch(const MicLayer& cut, int stretches, Op&& op) noexcept {
  const std::int64_t all = cut.before[static_cast<std::size_t>(cut.parts)];
  int k = 0;
  for (int c = 0; c < stretches; ++c) {
    const int first = k;
    while (k < cut.most_bins() &&
           std::int64_t{cut.first[static_cast<std::size_t>(k)]} * stretches < all * (c + 1))
      ++k;
    op(c, first, k);
  }
}

/// What the longest of `stretches` stretches takes, with one microphone that moves.
double stretch_ns(const MicFilters::Spec& s, const MicLayer& cut, int stretches) noexcept {
  int most = 0;  // bins of all parts
  each_stretch(cut, stretches, [&](int, int first, int end) noexcept {
    most =
        std::max(most, cut.first[static_cast<std::size_t>(end)] - cut.first[static_cast<std::size_t>(first)]);
  });
  return bin_ns(s, cut) * most;
}

}  // namespace

/// 1 for no stages.
int MicFilters::Stages::most_cut() const noexcept {
  int most = 1;
  for (int i = 0; i < count; ++i) most = std::max(most, stage[at(i)].cut);
  return most;
}

/// 0 for no stages.
double MicFilters::Stages::longest_ns() const noexcept {
  double most = 0.0;
  for (int i = 0; i < count; ++i) most = std::max(most, stage[at(i)].ns);
  return most;
}

/// Steps follow each other in one stage as long as they stay below the grain together. One that is above it
/// by itself is a stage of its own, and shared.
MicFilters::Stages MicFilters::stages_of(const double* ns, int steps, double grain_ns) noexcept {
  Stages all;
  for (int i = 0; i < steps; ++i) {
    const int cut = static_cast<int>(std::ceil(ns[i] / grain_ns));
    const bool goes_on = all.count > 0 && cut == 1 && all.stage[at(all.count - 1)].cut == 1 &&
                         all.stage[at(all.count - 1)].ns + ns[i] <= grain_ns;
    if (!goes_on) all.stage[at(all.count++)] = {i, i, cut, 0.0};
    Stage& last = all.stage[at(all.count - 1)];
    last.end = i + 1, last.ns += ns[i] / cut;
  }
  return all;
}

/// From the transforms, whose stages follow from the grain, over how many of them fit side by side, to what
/// is left for the products.
MicFilters::Course MicFilters::try_course(const Spec& s, int j, int units, double grain_ns) noexcept {
  const MicLayer& cut = s.plan->layer(j);
  const int steps = cut.hop / s.plan->tick() * kSteps, sets = sets_for(s);
  Course c;
  double ns[Stages::kMost], there_ns = 0.0, back_ns = 0.0;
  int n = transform_ns(cut, false, ns);
  for (int i = 0; i < n; ++i) there_ns += ns[i];
  c.there = stages_of(ns, n, grain_ns);
  n = transform_ns(cut, true, ns);
  for (int i = 0; i < n; ++i) back_ns += ns[i];
  c.back = stages_of(ns, n, grain_ns);
  // 1. The transforms. Short ones a unit does whole, and several of them.
  c.share = std::max(c.there.most_cut(), c.back.most_cut());
  c.at_once = units / c.share;
  if (c.at_once == 0) return {};
  if (c.there.count == 1 && c.share == 1)
    c.together = std::clamp(static_cast<int>(grain_ns / there_ns), 1, cut.groups);
  c.turning = up(cut.groups, c.at_once * c.together) * c.there.count;
  c.returning = up(sets, c.at_once) * c.back.count;
  // 2. The sound, in the layer's own step of its last round (the file's overview).
  c.adding = steps - kSteps + MicPlan::kLayers - 1 - j;
  c.pieces = static_cast<int>(std::ceil(kAddNs * cut.hop / grain_ns));
  const double adding = kAddNs * cut.hop / c.pieces * up(s.mics * c.pieces, units);
  if (adding > grain_ns) return {};
  // 3. The products, in the steps that are left, and in as few as keep their stretches short. No stretch is
  // shorter than a bin.
  const int left = c.adding - c.turning - c.returning;
  const double products = products_ns(s, cut);
  if (bin_ns(s, cut) * cut.parts > grain_ns) return {};
  c.multiplying = std::max(1, static_cast<int>(products / (units * grain_ns)));
  while (c.multiplying <= left && stretch_ns(s, cut, units * c.multiplying) > grain_ns) ++c.multiplying;
  if (c.multiplying > left) return {};
  c.units = units;
  c.mean_ns =
      (there_ns * cut.groups + products + back_ns * sets + kAddNs * cut.hop * s.mics) / (steps * units);
  c.longest_ns = std::max({c.there.longest_ns() * c.together, stretch_ns(s, cut, units * c.multiplying),
                           c.back.longest_ns(), adding});
  return c;
}

/// Each step by itself. The strings' forces come in pieces of different lengths, so there the units are
/// counted until the longest share is short enough.
MicFilters::First MicFilters::first_of(const Spec& s) noexcept {
  const MicLayer& cut = s.plan->layer(0);
  const double grain_ns = 1e3 * s.longest_unit_us;
  const auto shared = [&](double all_ns, int most) noexcept {
    return std::clamp(static_cast<int>(std::ceil(all_ns / grain_ns)), 1, most);
  };
  double ns[Stages::kMost];
  First f;
  // 0. The forces. No unit can be shorter than the longest piece.
  double forces = 0.0, piece = 0.0;
  for (std::size_t r = 0; r + 1 < s.run.size(); ++r)
    forces += run_ns(s, r), piece = std::max(piece, run_ns(s, r) / kQuarters);
  const int pieces = kQuarters * static_cast<int>(s.run.size() - 1);
  const double goal = std::max(grain_ns, piece) * (1.0 + 1e-9);  // the shares are sums that round
  f.units[0] = shared(forces, pieces);
  while (f.units[0] < pieces && longest_share(s, f.units[0]) > goal) ++f.units[0];
  // 1. The transforms, each with its way into the ring.
  double group = kRingNs * s.plan->tick();
  for (int i = transform_ns(cut, false, ns) - 1; i >= 0; --i) group += ns[i];
  f.units[1] = up(cut.groups, std::max(1, static_cast<int>(grain_ns / group)));
  // 2. The products.
  const double products = products_ns(s, cut);
  f.units[2] = shared(products, cut.most_bins());
  while (f.units[2] < cut.most_bins() && stretch_ns(s, cut, f.units[2]) > grain_ns) ++f.units[2];
  // 3. The way back, for four microphones at a time, and their sound.
  double set = kVoices / 2 * kAddNs * cut.hop;
  for (int i = transform_ns(cut, true, ns) - 1; i >= 0; --i) set += ns[i];
  f.units[3] = sets_for(s);
  const std::array<double, kSteps> all{forces, cut.groups * group, products, sets_for(s) * set};
  for (std::size_t g = 0; g < all.size(); ++g) f.mean_ns[g] = all[g] / f.units[g];
  f.longest_ns = std::max({longest_share(s, f.units[0]), up(cut.groups, f.units[1]) * group,
                           stretch_ns(s, cut, f.units[2]), set});
  return f;
}

/// If nothing keeps below the grain, a coarser one is tried.
MicFilters::Course MicFilters::course_of(const Spec& s, int j) noexcept {
  for (double grain_ns = 1e3 * s.longest_unit_us;; grain_ns *= 1.25)
    for (int units = 1; units <= kMostUnits; ++units) {
      const Course c = try_course(s, j, units, grain_ns);
      if (c.units > 0) return c;
    }
}

// ===========================================================================================================
// Plan time: how much memory it takes
// ===========================================================================================================

namespace {

/// Sixteen numbers that share no cache line with any others, on any machine: what one unit writes shall not
/// lie on a line that another one writes.
struct alignas(rt::kSharingGranule) Line {
  double x[rt::kSharingGranule / sizeof(double)];
};
constexpr std::size_t kLine = rt::kSharingGranule / sizeof(double);  ///< numbers of a line

/// Lines for n numbers.
constexpr std::size_t lines(std::size_t n) noexcept { return (n + kLine - 1) / kLine; }

}  // namespace

/// How many numbers, or other things, each array of the filters has.
struct MicFilters::Sizes {
  // The forces on their way.
  std::size_t in = 0;         ///< in_
  std::size_t input = 0;      ///< input_
  std::size_t turned = 0;     ///< turned_; 0 if the inputs are the points
  std::size_t on_point = 0;   ///< on_point_; 0 if the inputs are the points
  std::size_t feed = 0;       ///< feed_
  std::size_t feeds = 0;      ///< feed_input_ and feed_weight_: pairs of a point and an input that pushes it
  std::size_t runs = 0;       ///< run_
  std::size_t weights = 0;    ///< weight_
  std::size_t patterns = 0;   ///< number_
  std::size_t stretches = 0;  ///< stretch_
  std::size_t borders = 0;    ///< stretch_border_
  std::size_t fresh = 0;      ///< fresh_
  std::size_t rings = 0;      ///< ring_
  std::size_t force = 0;      ///< force_
  // The filters and the store of sound.
  std::size_t tables = 0;  ///< state_
  std::size_t table = 0;   ///< table_
  std::size_t ramp = 0;    ///< ramp_
  std::size_t sound = 0;   ///< sound_
  std::size_t goals = 0;   ///< goal_
  int future = 0;          ///< future_, no array: how far beyond a round's first sample it writes
  /// ... and of one layer.
  struct OfLayer {
    Course course;            ///< no array: who does what when
    std::size_t past = 0;     ///< Layer::past
    std::size_t slots = 0;    ///< Layer::slot
    std::size_t sum = 0;      ///< Layer::sum
    std::size_t sound = 0;    ///< Layer::sound
    std::size_t turning = 0;  ///< Layer::turning
    std::size_t border = 0;   ///< Layer::border
  };
  std::array<OfLayer, MicPlan::kLayers> layer;  ///< each layer's
  First first;                                  ///< no array: how the first layer's steps are cut
};

/// The block itself, and the ticks that come in from its end to the round in which the last transform begins:
/// only a transform's first step reads the forces.
int MicFilters::ring_ticks(const MicLayer& cut, const Course& course, int tick) noexcept {
  const int later = course.turning > 0 ? 1 + (course.turning - course.there.count) / kSteps : 0;
  return cut.size / tick + later;
}

/// Every size in one place, for required_bytes() and init() alike.
MicFilters::Sizes MicFilters::sizes(const Spec& s) noexcept {
  const MicPlan& plan = *s.plan;
  const int stride = up(s.inputs, kMicLanes) * kMicLanes, sets = sets_for(s);
  const std::size_t tick = at(plan.tick());
  Sizes z;
  // 1. The forces on their way to the patterns.
  z.in = 2 * tick * at(stride);
  z.input = at(s.inputs);
  if (!s.point.empty()) {
    z.turned = at(s.inputs) * tick;
    z.on_point = at(s.points) * tick;
    z.feed = at(s.points + 1);
    for (const double w : s.point_weight) z.feeds += w != 0.0 ? 1 : 0;
  }
  z.runs = s.run.size() - 1;
  z.patterns = patterns_of(s);
  for (std::size_t r = 0; r < z.runs; ++r) {
    int patterns = 0;
    for (std::size_t q = 0; q < z.patterns; ++q) patterns += run_of(s, q) == r ? 1 : 0;
    z.weights += at(up(patterns, kMicLanes) * kMicLanes) * at(s.run[r + 1] - s.run[r]);
  }
  z.stretches = z.runs * at(kQuarters);
  z.fresh = at(plan.patterns()) * tick;
  z.rings = at(plan.layer(0).groups);
  // 2. Who does what, and what the layers keep. The last layer comes first: it has the longest blocks and
  //    takes the fewest groups, and the groups that it leaves to the others need only their shorter rings.
  z.first = first_of(s);
  for (int j = MicPlan::kLayers - 1, done = 0; j >= 0; --j) {
    const MicLayer& cut = plan.layer(j);
    Sizes::OfLayer& of = z.layer[at(j)];
    if (j > 0) of.course = course_of(s, j);
    const Course& c = of.course;
    z.force += at(cut.groups - done) * 2 * at(ring_ticks(cut, c, plan.tick())) * tick * at(kMicLanes);
    done = cut.groups;
    of.past = at(cut.first[at(cut.most_bins())]) * at(cut.groups) * kPair;
    of.slots = at(cut.parts + 1);
    of.sum = at(sets) * 2 * at(cut.all_bins()) * at(kVoices);
    of.sound = at(sets) * at(cut.size) * at(kVoices);
    const int turners = j == 0 ? std::max(z.first.units[1], z.first.units[3]) : c.at_once;
    const int stretches = j == 0 ? z.first.units[2] : c.units * c.multiplying;
    of.turning = at(turners) * 2 * at(cut.size) * at(kMicLanes);
    of.border = at(stretches + 1);
    // Its output ends at E - G + s (the file's overview); its last round begins at E + H, the first layer's
    // at E.
    const int end = cut.start - cut.guard, last_round = j == 0 ? 0 : cut.hop;
    z.future = std::max(z.future, end - last_round);
  }
  z.borders = at(z.first.units[0] + 1);
  // 3. Tables and sound. Behind the present the store keeps what the longest delay reads, for sound that is
  //    taken a whole block of the host after it was made.
  z.tables = at(s.tables);
  z.table = z.tables * plan.numbers();
  z.ramp = static_cast<std::size_t>(plan.spec().sample_rate * kFade);
  const int back = GlidingDelay::reach(s.most_delay) + s.most_block + 2 * plan.tick();
  z.sound = at(s.mics) * std::bit_ceil(at(z.future + back));
  z.goals = at(up(s.most_block, plan.tick()) + 1) * at(s.mics);  // the ticks that such a block may touch
  return z;
}

/// In the order in which they are used, more or less.
template <class Op>
void MicFilters::each_array(const Sizes& z, Op&& op) noexcept {
  op(in_, z.in), op(input_, z.input), op(turned_, z.turned), op(on_point_, z.on_point);
  op(feed_, z.feed), op(feed_input_, z.feeds), op(feed_weight_, z.feeds);
  op(run_, z.runs), op(weight_, z.weights), op(number_, z.patterns);
  op(stretch_, z.stretches), op(stretch_border_, z.borders);
  op(fresh_, z.fresh), op(ring_, z.rings), op(force_, z.force);
  op(state_, z.tables), op(table_, z.table), op(ramp_, z.ramp), op(sound_, z.sound), op(goal_, z.goals);
  for (std::size_t j = 0; j < layer_.size(); ++j) {
    Layer& layer = layer_[j];
    const Sizes::OfLayer& of = z.layer[j];
    op(layer.past, of.past), op(layer.slot, of.slots), op(layer.sum, of.sum), op(layer.sound, of.sound);
    op(layer.turning, of.turning), op(layer.border, of.border);
  }
}

/// The arrays, the transforms' tables and the one of the delays. Numbers come in whole lines.
std::size_t MicFilters::required_bytes(const Spec& s) noexcept {
  if (invalid_field(s) != nullptr) return 0;
  std::size_t bytes = BetweenSamples::required_bytes();
  for (int j = 0; j < MicPlan::kLayers; ++j) bytes += RealFft<double>::required_bytes(s.plan->layer(j).size);
  MicFilters none;  // only the types of its arrays are asked for
  none.each_array(sizes(s), [&bytes]<class T>(const std::span<T>&, std::size_t n) noexcept {
    if constexpr (std::is_same_v<T, double>)
      bytes += Arena::bytes_for<Line>(lines(n));
    else
      bytes += Arena::bytes_for<T>(n);
  });
  return bytes;
}

// ===========================================================================================================
// Plan time: making the filters
// ===========================================================================================================

/// Memory first, then each part by itself, and at last the state of filters that have heard nothing.
Status MicFilters::init(Arena& arena, const Spec& s) noexcept {
  ready_ = false;
  if (invalid_field(s) != nullptr) return Status::invalid_argument;
  const Sizes z = sizes(s);
  each_array(z, [&arena]<class T>(std::span<T>& x, std::size_t n) noexcept {
    if constexpr (std::is_same_v<T, double>) {
      const std::span<Line> all = arena.alloc<Line>(lines(n));
      x = all.empty() ? std::span<double>() : std::span<double>(all.front().x, n);
    } else {
      x = arena.alloc<T>(n);
    }
  });
  if (arena.failed()) return Status::out_of_memory;
  if (const Status e = between_.init(arena); e != Status::ok) return e;
  for (int j = 0; j < MicPlan::kLayers; ++j)
    if (const Status e = layer_[at(j)].fft.init(arena, s.plan->layer(j).size); e != Status::ok) return e;

  plan_ = s.plan, tick_ = plan_->tick(), numbers_ = plan_->numbers();
  inputs_ = s.inputs, stride_ = up(s.inputs, kMicLanes) * kMicLanes, points_ = s.points;
  mics_ = s.mics, sets_ = sets_for(s), tables_ = s.tables, most_delay_ = s.most_delay;
  mask_ = z.sound / at(mics_) - 1, future_ = z.future;
  goals_ = static_cast<int>(z.goals / at(mics_));
  first_ = z.first;
  int later = 0;  // units of the later layers, in every step
  for (int j = 0; j < MicPlan::kLayers; ++j) {
    layer_[at(j)].course = z.layer[at(j)].course;
    later += layer_[at(j)].course.units;
  }
  for (int g = 0; g < kSteps; ++g) border_[at(g + 1)] = border_[at(g)] + first_.units[at(g)] + later;

  set_up_inputs(s);
  set_up_patterns(s);
  set_up_stretches(s);
  set_up_rings();
  for (int j = 0; j < MicPlan::kLayers; ++j) set_up_layer(j);
  constexpr double kPi = 3.14159265358979323846;
  const auto fade = static_cast<double>(ramp_.size());
  for (std::size_t i = 0; i < ramp_.size(); ++i)  // half a cosine: no corner at either end
    ramp_[i] = 0.5 - 0.5 * std::cos(kPi * (static_cast<double>(i) + 0.5) / fade);

  for (TableState& t : state_) t.owner.store(Owner::nobody, std::memory_order_relaxed), t.users = 0;
  order_.store(0, std::memory_order_relaxed);
  newest_.fill(kNone), on_.fill(true), way_.fill(0.0), offset_.fill(0.0);
  for (Layer& layer : layer_) layer.voice.fill(Voice{});
  for (GlidingDelay& d : delay_) d.init(between_, plan_->spec().sample_rate, 0.0);
  clear();
  ready_ = true;
  return Status::ok;
}

/// The runs' inputs one after the other, and for each point those that push it, in the order in which the
/// spec has them: a point's sum then writes to one place only.
void MicFilters::set_up_inputs(const Spec& s) noexcept {
  int place = 0;
  for (std::size_t r = 0; r < run_.size(); ++r) {
    run_[r].input = place;
    for (int i = 0; i < inputs_; ++i)
      if (run_pushed(s, i) == r) input_[at(place++)] = i;
    run_[r].inputs = place - run_[r].input;
  }
  if (s.point.empty()) return;
  int n = 0;
  for (int p = 0; p < points_; ++p) {
    feed_[at(p)] = n;
    const Run& run = run_[run_with(s, p)];
    for (int i = run.input; i < run.input + run.inputs; ++i)
      for (int k = 4 * input_[at(i)]; k < 4 * input_[at(i)] + 4; ++k) {
        if (s.point[at(k)] != p || s.point_weight[at(k)] == 0.0) continue;
        feed_input_[at(n)] = i, feed_weight_[at(n)] = s.point_weight[at(k)];
        ++n;
      }
  }
  feed_[at(points_)] = n;
}

/// Each run's patterns, eight at a time; where a run's last eight are not full, weights of zero fill them up.
void MicFilters::set_up_patterns(const Spec& s) noexcept {
  std::size_t place = 0, next_weight = 0;
  for (std::size_t r = 0; r < run_.size(); ++r) {
    Run& run = run_[r];
    run.point = s.run[r], run.points = s.run[r + 1] - s.run[r];
    run.patterns = 0, run.weight = next_weight, run.place = place;
    for (std::size_t q = 0; q < patterns_of(s); ++q)
      if (run_of(s, q) == r) number_[place++] = static_cast<int>(q), ++run.patterns;
    const int filled_up = up(run.patterns, kMicLanes) * kMicLanes;
    for (int first = 0; first < filled_up; first += kMicLanes)
      for (int p = run.point; p < run.point + run.points; ++p)
        for (int i = first; i < first + kMicLanes; ++i) {
          const bool there = i < run.patterns;
          const std::size_t q = there ? at(number_[run.place + at(i)]) : 0;
          weight_[next_weight++] = there ? s.pattern[at(p) * patterns_of(s) + q] : 0.0;
        }
  }
}

/// Every run in quarters of the tick, one run after the other, and of these pieces to each unit its share.
void MicFilters::set_up_stretches(const Spec& s) noexcept {
  const int samples = tick_ / kQuarters;
  for (std::size_t n = 0; n < stretch_.size(); ++n) {
    const int i = static_cast<int>(n);
    stretch_[n] = {i / kQuarters, i % kQuarters * samples, samples};
  }
  each_share(s, first_.units[0], [this](int unit, int first, int end, double) noexcept {
    stretch_border_[at(unit)] = first, stretch_border_[at(unit + 1)] = end;
  });
}

/// One after the other, each as long as the last layer that takes the group asks for: it has the longest
/// blocks.
void MicFilters::set_up_rings() noexcept {
  std::size_t place = 0;
  for (std::size_t g = 0; g < ring_.size(); ++g) {
    int j = MicPlan::kLayers - 1;
    while (plan_->layer(j).groups <= static_cast<int>(g)) --j;
    ring_[g] = {place, ring_ticks(plan_->layer(j), layer_[at(j)].course, tick_)};
    place += 2 * at(ring_[g].ticks) * at(tick_ * kMicLanes);
  }
}

/// The stretches as sizes() has counted them.
void MicFilters::set_up_layer(int j) noexcept {
  Layer& layer = layer_[at(j)];
  layer.cut = &plan_->layer(j);
  layer.rounds = layer.cut->hop / tick_;
  each_stretch(*layer.cut, static_cast<int>(layer.border.size()) - 1,
               [&layer](int c, int first, int end) noexcept {
                 layer.border[at(c)] = first, layer.border[at(c + 1)] = end;
               });
}

/// Zero everywhere. Nothing is left to hear of any older table, so every layer goes over to the newest at
/// once.
void MicFilters::clear() noexcept BDSM_NONBLOCKING {
  for (std::span<double> x : {in_, fresh_, force_, sound_}) std::fill(x.begin(), x.end(), 0.0);
  filled_ = writing_ = 0;
  round_ = taken_ = 0;
  for (Layer& layer : layer_) {
    for (std::span<double> x : {layer.past, layer.sum, layer.sound}) std::fill(x.begin(), x.end(), 0.0);
    std::fill(layer.slot.begin(), layer.slot.end(), 0);
    layer.round = 0;
    layer.end = 0;
    for (int m = 0; m < mics_; ++m) {
      Voice& v = layer.voice[at(m)];
      const Voice before = v;
      v = Voice{};
      v.now = on_[at(m)] ? newest_[at(m)] : kNone;
      hold(v.now);
      let_go(before.now), let_go(before.next);
    }
  }
  for (int m = 0; m < mics_; ++m) {
    const double d = delay_for(m);
    for (int i = 0; i < goals_; ++i) goal_[at(i * mics_ + m)] = d;
    delay_[at(m)].rest(d);
  }
}

// ===========================================================================================================
// The builder's side
// ===========================================================================================================

/// The first free one.
int MicFilters::borrow() noexcept {
  for (int t = 0; t < tables_; ++t) {
    Owner expected = Owner::nobody;
    // Acquire: what the audio thread's helpers read of the table comes before what the builder writes.
    if (state_[at(t)].owner.compare_exchange_strong(expected, Owner::builder, std::memory_order_acquire,
                                                    std::memory_order_relaxed))
      return t;
  }
  return kNone;
}

/// What the audio thread has to know of the table, and then the word that lets it look.
void MicFilters::hand_over(int table, int mic, double delay, std::int64_t from) noexcept {
  TableState& t = state_[at(table)];
  t.mic = mic, t.delay = delay, t.from = from;
  t.order = order_.fetch_add(1, std::memory_order_relaxed);
  // Release: the numbers and the four words above are there when the audio thread sees `ready`.
  t.owner.store(Owner::ready, std::memory_order_release);
}

/// Free again, as if it had not been borrowed.
void MicFilters::give_back(int table) noexcept {
  state_[at(table)].owner.store(Owner::nobody, std::memory_order_release);
}

// ===========================================================================================================
// The audio path: samples in, samples out
// ===========================================================================================================

/// A copy, so that the rest can wait until the tick is full.
void MicFilters::put(const double* x) noexcept BDSM_NONBLOCKING {
  double* const tick = &in_[at(writing_ * tick_ * stride_)];
  if (filled_ == 0) by_input_[at(writing_)] = false;  // the first forces decide (the file's overview)
  if (by_input_[at(writing_)])
    for (int i = 0; i < inputs_; ++i) tick[at(i * tick_ + filled_)] = x[input_[at(i)]];
  else
    std::memcpy(tick + at(filled_ * stride_), x, at(inputs_) * sizeof(double));
  ++filled_;
}

/// A copy too. Each input's samples stay together, and the inputs come in the order of their runs, as the
/// round wants them.
void MicFilters::put(const double* x, int n) noexcept BDSM_NONBLOCKING {
  double* const tick = &in_[at(writing_ * tick_ * stride_)];
  if (filled_ == 0) by_input_[at(writing_)] = true;
  const bool together = by_input_[at(writing_)];  // not if the tick has begun sample by sample
  const int next = together ? 1 : stride_;        // from one sample of an input to its next one
  for (int i = 0; i < inputs_; ++i) {
    const int input = input_[at(i)];
    double* const to = together ? tick + at(i * tick_ + filled_) : tick + at(filled_ * stride_ + input);
    if (x == nullptr) {
      for (int t = 0; t < n; ++t) to[at(t * next)] = 0.0;
    } else if (together) {
      std::memcpy(to, x + at(input * n), at(n) * sizeof(double));
    } else {
      for (int t = 0; t < n; ++t) to[at(t * next)] = x[at(input * n + t)];
    }
  }
  filled_ += n;
}

/// Microphone by microphone, and tick by tick, because each tick has a goal of its own for the delay, which
/// begin() has left there. (By the time the samples are taken later ticks may have begun.)
void MicFilters::take(double* const* out, int n) noexcept BDSM_NONBLOCKING {
  for (int m = 0; m < mics_; ++m) {
    const double* const stored = &sound_[at(m) * (mask_ + 1)];
    for (int done = 0; done < n;) {
      const std::int64_t t = taken_ + done;
      const int run = std::min(n - done, tick_ - static_cast<int>(t % tick_));
      delay_[at(m)].aim(goal_[at(static_cast<int>(t / tick_ % goals_) * mics_ + m)]);
      delay_[at(m)].run(stored, mask_, t, out[m] + done, run);
      done += run;
    }
  }
  taken_ += n;
}

/// The way of the microphone's newest table with the player's offset, within what the store of sound holds.
double MicFilters::delay_for(int m) const noexcept BDSM_NONBLOCKING {
  return std::clamp(way_[at(m)] + offset_[at(m)], 0.0, static_cast<double>(most_delay_));
}

// ===========================================================================================================
// The start of a round
// ===========================================================================================================

/// The tick that put() has filled becomes the round's; tables, blocks and delays move on.
void MicFilters::begin() noexcept BDSM_NONBLOCKING {
  writing_ ^= 1, filled_ = 0;
  ++round_;
  // 1. The store of sound is a ring: the tick that this round is the first to reach held sound that everybody
  //    has taken long ago.
  const std::int64_t reached = round_ * tick_ + future_;
  for (int m = 0; m < mics_; ++m) {
    double* const stored = &sound_[at(m) * (mask_ + 1)];
    for (std::int64_t t = reached - tick_; t < reached; ++t)
      stored[static_cast<std::size_t>(t) & mask_] = 0.0;
  }
  // 2. New tables, and the ways that come with them.
  take_new_tables();
  for (int m = 0; m < mics_; ++m) goal_[at(static_cast<int>(round_ % goals_) * mics_ + m)] = delay_for(m);
  // 3. Every layer's next round. The first layer begins a block in every round, with this tick as its last. A
  //    later one begins when the round before had completed its input.
  for (std::size_t j = 0; j < layer_.size(); ++j) {
    Layer& layer = layer_[j];
    layer.round = j == 0 ? 0 : static_cast<int>((round_ - 1) % layer.rounds);
    if (layer.round > 0) continue;
    layer.end = j == 0 ? round_ : round_ - 1;
    for (int n = 1; n <= layer.cut->parts; ++n)  // the oldest spectra give way
      layer.slot[at(n)] = (layer.slot[at(n)] + n - 1) % n;
    change_voices(layer);
  }
}

/// Of the tables that are ready and may be heard by now, the newest for each microphone takes the place of
/// its last one. The others are free again unheard.
void MicFilters::take_new_tables() noexcept BDSM_NONBLOCKING {
  std::array<int, kMostMics> best;
  best.fill(kNone);
  for (int t = 0; t < tables_; ++t) {
    TableState& table = state_[at(t)];
    // Acquire: hand_over()'s release.
    if (table.owner.load(std::memory_order_acquire) != Owner::ready) continue;
    if (table.from > round_ * tick_) continue;  // not yet
    table.owner.store(Owner::audio, std::memory_order_relaxed);
    if (table.mic < 0 || table.mic >= mics_) {  // nobody's
      let_go(t);
      continue;
    }
    int& other = best[at(table.mic)];
    const bool newer = other == kNone || table.order > state_[at(other)].order;
    let_go(newer ? other : t);
    if (newer) other = t;
  }
  for (int m = 0; m < mics_; ++m) {
    const int table = best[at(m)];
    if (table == kNone) continue;
    hold(table);
    let_go(newest_[at(m)]);
    newest_[at(m)] = table, way_[at(m)] = state_[at(table)].delay;
  }
}

/// A block of the layer begins. The fades have gone on by the block before; those that are over end, and
/// where the microphone has a newer table, or has been turned on or off, one begins.
void MicFilters::change_voices(Layer& layer) noexcept BDSM_NONBLOCKING {
  for (int m = 0; m < mics_; ++m) {
    Voice& v = layer.voice[at(m)];
    if (v.fades) v.at += layer.cut->hop;
    if (v.fades && v.at >= static_cast<int>(ramp_.size())) {
      let_go(v.now);
      v.now = v.next, v.next = kNone, v.fades = false;
    }
    const int wanted = on_[at(m)] ? newest_[at(m)] : kNone;
    if (v.fades || wanted == v.now) continue;
    hold(wanted);
    v.next = wanted, v.at = 0, v.fades = true;
  }
}

/// Counted by the audio thread alone.
void MicFilters::hold(int table) noexcept BDSM_NONBLOCKING {
  if (table != kNone) ++state_[at(table)].users;
}

/// Without any user the table is free.
void MicFilters::let_go(int table) noexcept BDSM_NONBLOCKING {
  if (table == kNone) return;
  TableState& t = state_[at(table)];
  if (t.users > 0) --t.users;
  // Release: whoever borrows it next writes after the last piece has read it, which was before begin().
  if (t.users == 0) t.owner.store(Owner::nobody, std::memory_order_release);
}

// ===========================================================================================================
// The work of a round
// ===========================================================================================================

/// The units of a step are the first layer's and then those of the later layers.
void MicFilters::unit(int p) noexcept BDSM_NONBLOCKING {
  const int step = step_of(p);
  int i = p - border_[at(step)];
  if (i < first_.units[at(step)]) return first_layer(step, i);
  i -= first_.units[at(step)];
  int j = 1;
  for (; i >= layer_[at(j)].course.units; ++j) i -= layer_[at(j)].course.units;
  later_layer(j, step, i);
}

/// There are only four.
int MicFilters::step_of(int p) const noexcept BDSM_NONBLOCKING {
  int step = 0;
  while (p >= border_[at(step + 1)]) ++step;
  return step;
}

/// The order that a thread alone needs; any other within a step gives the same.
void MicFilters::run() noexcept BDSM_NONBLOCKING {
  for (int p = 0; p < border_[kSteps]; ++p) unit(p);
}

/// The first layer's, or that of one of the courses.
double MicFilters::longest_unit_ns() const noexcept {
  double most = first_.longest_ns;
  for (const Layer& layer : layer_) most = std::max(most, layer.course.longest_ns);
  return most;
}

/// As unit() finds whose it is.
int MicFilters::cost_of(int p) const noexcept {
  const int step = step_of(p);
  int i = p - border_[at(step)], j = 1;
  double ns = first_.mean_ns[at(step)];
  if (i >= first_.units[at(step)]) {
    i -= first_.units[at(step)];
    for (; i >= layer_[at(j)].course.units; ++j) i -= layer_[at(j)].course.units;
    ns = layer_[at(j)].course.mean_ns;
  }
  return std::max(1, static_cast<int>(ns));
}

/// The four steps of the overview, one after the other in every round.
void MicFilters::first_layer(int step, int i) noexcept BDSM_NONBLOCKING {
  Layer& layer = layer_[0];
  const int units = first_.units[at(step)];
  if (step == 0) {
    for (int k = stretch_border_[at(i)]; k < stretch_border_[at(i + 1)]; ++k) onto_patterns(stretch_[at(k)]);
  } else if (step == 1) {
    for (int g = share(layer.cut->groups, i, units); g < share(layer.cut->groups, i + 1, units); ++g) {
      into_ring(g);
      layer.fft.forward(block_of(layer, g), spectrum_of(layer, g), &layer.turning[at(i) * layer.fft.work()]);
    }
  } else if (step == 2) {
    multiply(0, i);
  } else {
    for (int set = share(sets_, i, units); set < share(sets_, i + 1, units); ++set) {
      if (!is_heard(layer, set)) continue;
      const std::size_t bins = at(layer.cut->all_bins() * kVoices);
      const double* const real = &layer.sum[2 * at(set) * bins];
      layer.fft.inverse(real, real + bins, &layer.sound[at(set * layer.cut->size * kVoices)],
                        &layer.turning[at(i) * layer.fft.work()]);
      for (int m = set * kVoices / 2; m < std::min(mics_, (set + 1) * kVoices / 2); ++m)
        add_sound(layer, m, 0, 1);
    }
  }
}

/// As the course has it.
void MicFilters::later_layer(int j, int step, int i) noexcept BDSM_NONBLOCKING {
  Layer& layer = layer_[at(j)];
  const Course& c = layer.course;
  step += layer.round * kSteps;  // of the block's
  if (step == c.adding) {
    const int pieces = mics_ * c.pieces;
    for (int n = share(pieces, i, c.units); n < share(pieces, i + 1, c.units); ++n)
      add_sound(layer, n / c.pieces, n % c.pieces, c.pieces);
    return;
  }
  if (step < c.turning) return turn(layer, step, i);
  step -= c.turning;
  if (step < c.multiplying) return multiply(j, step * c.units + i);
  step -= c.multiplying;
  if (step < c.returning) turn_back(layer, step, i);
}

// -- Forces -------------------------------------------------------------------------------------------------

/// y_p(t) = sum over the inputs i that push the point p of weight_i x_i(t), for the points of a run.
void MicFilters::onto_points(const Run& run, int first, int samples) noexcept BDSM_NONBLOCKING {
  // 1. Each input's samples side by side. If they did not come so, they are turned round: eight samples at a
  //    time, so that neither side jumps from line to line of the memory.
  const double* const in = &in_[at((writing_ ^ 1) * tick_ * stride_)];
  const bool turn = !by_input_[at(writing_ ^ 1)];
  for (int t = first; turn && t < first + samples; t += kMicLanes)
    for (int i = run.input; i < run.input + run.inputs; ++i)
      for (int k = t; k < t + kMicLanes; ++k) turned_[at(i * tick_ + k)] = in[k * stride_ + input_[at(i)]];
  const double* const forces = turn ? turned_.data() : in;
  // 2. The sums, sixteen samples at a time: enough of them side by side to keep the processor busy.
  constexpr int kSamples = 16, kSums = kSamples / kWidth;
  for (int p = run.point; p < run.point + run.points; ++p)
    for (int t = first; t < first + samples; t += kSamples) {
      Vec sum[kSums];
      for (Vec& v : sum) v = Vec::zero();
      for (int e = feed_[at(p)]; e < feed_[at(p + 1)]; ++e) {
        const Vec weight = Vec::broadcast(feed_weight_[at(e)]);
        const double* const x = forces + at(feed_input_[at(e)] * tick_ + t);
        for (int j = 0; j < kSums; ++j) sum[j] = fmadd(weight, Vec::load(x + j * kWidth), sum[j]);
      }
      for (int j = 0; j < kSums; ++j) store(&on_point_[at(p * tick_ + t + j * kWidth)], sum[j]);
    }
}

/// f_q(t) = sum over the points p of W_pq y_p(t), for the run's patterns q; a pattern moves the points of one
/// run only.
void MicFilters::onto_patterns(const Stretch& piece) noexcept BDSM_NONBLOCKING {
  const Run& run = run_[at(piece.run)];
  // Without strings' ends the inputs are the points, in the same order, and lie as they came.
  const bool ends = !on_point_.empty();
  if (ends) onto_points(run, piece.sample, piece.samples);
  const double* const y = ends ? on_point_.data() : &in_[at((writing_ ^ 1) * tick_ * stride_)];
  const bool together = ends || by_input_[at(writing_ ^ 1)];  // each point's samples lie side by side
  const std::ptrdiff_t next_point = together ? tick_ : 1, next_sample = together ? 1 : stride_;
  const double* weights = &weight_[run.weight];
  for (int first = 0; first < run.patterns; first += kMicLanes, weights += run.points * kMicLanes) {
    double* to[kMicLanes];
    const int used = std::min(kMicLanes, run.patterns - first);
    for (int l = 0; l < used; ++l) to[l] = &fresh_[at(number_[run.place + at(first + l)] * tick_)];
    for (int t = piece.sample; t < piece.sample + piece.samples; t += kSamplesAtOnce) {
      double f[kSamplesAtOnce][kMicLanes];
      eight_patterns(y + run.point * next_point + t * next_sample, next_point, next_sample, weights,
                     run.points, f);
      for (int l = 0; l < used; ++l)
        for (int i = 0; i < kSamplesAtOnce; ++i) to[l][t + i] = f[i][l];
    }
  }
}

/// Sample by sample, the eight patterns side by side, and the whole tick a second time a ring further on (the
/// file's overview).
void MicFilters::into_ring(int group) noexcept BDSM_NONBLOCKING {
  const Ring& ring = ring_[at(group)];
  const std::size_t numbers = at(tick_ * kMicLanes);
  double* const to = &force_[ring.place + static_cast<std::size_t>((round_ - 1) % ring.ticks) * numbers];
  const double* const from = &fresh_[at(group * kMicLanes * tick_)];
  for (int t = 0; t < tick_; t += kMicLanes)
    for (int l = 0; l < kMicLanes; ++l)
      for (int k = t; k < t + kMicLanes; ++k) to[k * kMicLanes + l] = from[l * tick_ + k];
  std::memcpy(to + at(ring.ticks) * numbers, to, numbers * sizeof(double));
}

// -- Transforms and products --------------------------------------------------------------------------------

/// The block's first tick may lie before the first sample: there the ring holds zeros.
const double* MicFilters::block_of(const Layer& layer, int group) const noexcept BDSM_NONBLOCKING {
  const Ring& ring = ring_[at(group)];
  const std::int64_t first = layer.end - layer.cut->size / tick_;
  const std::int64_t place = (first % ring.ticks + ring.ticks) % ring.ticks * tick_ * kMicLanes;
  return &force_[ring.place + static_cast<std::size_t>(place)];
}

/// As far up as any part of the layer needs it.
RealFft<double>::Spectrum<MicFilters::Place> MicFilters::spectrum_of(const Layer& layer,
                                                                     int group) noexcept BDSM_NONBLOCKING {
  const MicLayer& cut = *layer.cut;
  double* const to = &layer.past[at(group) * kPair];
  return {to, to + kMicLanes, {cut.first.data(), layer.slot.data(), cut.groups * kBin}, cut.most_bins()};
}

/// The groups come in batches, `at_once` times `together` of them; a batch goes through all stages before the
/// next one begins. The units of a transform are neighbors, and stay with it: what they need lies in their
/// thread's cache.
void MicFilters::turn(Layer& layer, int step, int i) noexcept BDSM_NONBLOCKING {
  const Course& c = layer.course;
  const Stage& stage = c.there.stage[at(step % c.there.count)];
  const int place = i / c.share, piece = i % c.share;
  if (place >= c.at_once || piece >= stage.cut) return;
  const int first = (step / c.there.count * c.at_once + place) * c.together;
  for (int g = first; g < std::min(first + c.together, layer.cut->groups); ++g) {
    const auto to = spectrum_of(layer, g);
    for (int n = stage.first; n < stage.end; ++n) {
      const int things = layer.fft.forward_things(n, to.bins);
      layer.fft.forward_step(n, share(things, piece, stage.cut), share(things, piece + 1, stage.cut),
                             block_of(layer, g), to, &layer.turning[at(place) * layer.fft.work()]);
    }
  }
}

/// A set of eight voices is four microphones with two tables each. The sets come in batches as the groups do.
void MicFilters::turn_back(Layer& layer, int step, int i) noexcept BDSM_NONBLOCKING {
  const Course& c = layer.course;
  const Stage& stage = c.back.stage[at(step % c.back.count)];
  const int place = i / c.share, piece = i % c.share, set = step / c.back.count * c.at_once + place;
  if (place >= c.at_once || piece >= stage.cut) return;
  if (set >= sets_ || !is_heard(layer, set)) return;
  const std::size_t bins = at(layer.cut->all_bins() * kVoices);
  const double* const real = &layer.sum[2 * at(set) * bins];
  for (int n = stage.first; n < stage.end; ++n) {
    const int things = layer.fft.inverse_things(n);
    layer.fft.inverse_step(n, share(things, piece, stage.cut), share(things, piece + 1, stage.cut), real,
                           real + bins, &layer.sound[at(set * layer.cut->size * kVoices)],
                           &layer.turning[at(place) * layer.fft.work()]);
  }
}

/// A microphone that is off, or has no table yet, has no voice.
bool MicFilters::is_heard(const Layer& layer, int set) const noexcept BDSM_NONBLOCKING {
  for (int m = set * kVoices / 2; m < std::min(mics_, (set + 1) * kVoices / 2); ++m)
    if (layer.voice[at(m)].now != kNone || layer.voice[at(m)].next != kNone) return true;
  return false;
}

/// A microphone's voices are 2 m, its present table, and 2 m + 1, the one that fades in.
int MicFilters::voices_of(const Layer& layer, int* voice,
                          const double** table) const noexcept BDSM_NONBLOCKING {
  int n = 0;
  for (int m = 0; m < mics_; ++m)
    for (const bool next : {false, true}) {
      const int t = next ? layer.voice[at(m)].next : layer.voice[at(m)].now;
      if (t == kNone) continue;
      voice[n] = 2 * m + (next ? 1 : 0), table[n] = &table_[at(t) * numbers_];
      ++n;
    }
  return n;
}

/// Y_v[k] = sum over the parts p of sum over the patterns q of H_vpq[k] X_q[k, p blocks ago], for the bins k
/// of a stretch and every voice v that is heard. The newest block goes with the first part, and the blocks
/// before it stand behind it in their ring: to its end first, and then from its beginning. A bin's ring has
/// as many slots as there are parts with that bin, so table and spectra are read from one end to the other.
void MicFilters::multiply(int j, int stretch) noexcept BDSM_NONBLOCKING {
  Layer& layer = layer_[at(j)];
  const MicLayer& cut = *layer.cut;
  int voice[2 * kMostMics];
  const double* table[2 * kMostMics];
  const int voices = voices_of(layer, voice, table);
  const std::ptrdiff_t row = cut.groups * kBin;  // numbers of a bin in one part
  const std::size_t imag = at(cut.all_bins() * kVoices);
  for (int k = layer.border[at(stretch)]; k < layer.border[at(stretch + 1)]; ++k) {
    // The lanes of voices that nobody hears are silent.
    double* const to = &layer.sum[at(k * kVoices)];
    for (std::size_t half = 0; half < 2 * at(sets_); ++half) std::fill_n(to + half * imag, kVoices, 0.0);
    const std::size_t place = plan_->at(j, 0, k, 0);
    const double* const x = &layer.past[place - cut.place];
    const int parts = cut.parts_with(k), newest = layer.slot[at(parts)], to_the_end = parts - newest;
    for (int v = 0; v < voices; ++v) {
      const double* const h = table[v] + place;
      Products sum;
      sum.add(h, x + newest * row, static_cast<std::ptrdiff_t>(to_the_end) * cut.groups);
      sum.add(h + to_the_end * row, x, static_cast<std::ptrdiff_t>(newest) * cut.groups);
      double* const its = to + 2 * at(voice[v] / kVoices) * imag + voice[v] % kVoices;
      its[0] = sum.real(), its[imag] = sum.imag();
    }
  }
}

// -- Sound --------------------------------------------------------------------------------------------------

/// The good part of the way back, H samples of it, to the samples where the file's overview puts them. The
/// pieces are whole ticks, so that no two of them write to one cache line.
void MicFilters::add_sound(const Layer& layer, int m, int piece, int pieces) noexcept BDSM_NONBLOCKING {
  const MicLayer& cut = *layer.cut;
  const std::int64_t due = layer.end * tick_ - cut.hop - cut.guard + cut.start;
  const int fade = static_cast<int>(ramp_.size());
  const Voice& v = layer.voice[at(m)];
  if (v.now == kNone && v.next == kNone) return;
  const int set = 2 * m / kVoices, lane = 2 * m % kVoices;
  const double* const y = &layer.sound[at((set * cut.size + cut.hop + cut.guard) * kVoices + lane)];
  double* const stored = &sound_[at(m) * (mask_ + 1)];
  const int first = share(layer.rounds, piece, pieces) * tick_,
            end = share(layer.rounds, piece + 1, pieces) * tick_;
  for (int i = first; i < end; ++i) {
    double s = y[i * kVoices];
    if (v.fades) {
      // The lane of a voice without a table is silent, so this is also how a microphone comes and goes.
      const double weight = v.at + i < fade ? ramp_[at(v.at + i)] : 1.0;
      s = fmadd(weight, y[i * kVoices + 1] - s, s);
    }
    stored[static_cast<std::size_t>(due + i) & mask_] += s;
  }
}

}  // namespace bdsm::output
