// -- Output / MicFilters: how the forces become sound, step by step -----------------------------------------
// OBJECT:    the memory of MicFilters, its tables' owners, and the pieces of a round: forces onto points and
//            patterns, transforms, products, the way back, the fades.
// INVARIANT: a piece writes only what no other piece of its round reads or writes, but for what prepare()
//            leaves for its group's units and those for its finish(). Every sum has one order, whatever the
//            width of the vectors.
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
// Where the forces lie. Each group of eight patterns has a ring of ticks, and every tick is stored twice, a
// ring's length apart: so any stretch no longer than the ring lies in one piece, and the transforms can read
// it where it is. A ring holds the longest block that uses it and the ticks that arrive while that block's
// transforms wait their turn.

#include "bdsm/output/mic_filters.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>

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

/// One bin of one part for one voice: sum += h x, complex, lane by lane, over `groups` groups in their order.
/// h and x hold for each group eight real parts and eight imaginary ones, and so does sum.
///
/// The four kinds of real products have a sum each: a processor begins the next addition to a sum only when
/// the last one is done, but it can keep four of them going at a time.
BDSM_ALWAYS_INLINE void add_products(const double* BDSM_RESTRICT h, const double* BDSM_RESTRICT x, int groups,
                                     double* BDSM_RESTRICT sum) noexcept BDSM_NONBLOCKING {
  Vec real_real[kVecs], imag_imag[kVecs], real_imag[kVecs], imag_real[kVecs];
  BDSM_SIMD_UNROLL
  for (int j = 0; j < kVecs; ++j) real_real[j] = imag_imag[j] = real_imag[j] = imag_real[j] = Vec::zero();
  for (int g = 0; g < groups; ++g, h += kBin, x += kBin) {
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
  BDSM_SIMD_UNROLL
  for (int j = 0; j < kVecs; ++j) {
    double *const real = sum + j * kWidth, *const imag = real + kMicLanes;
    store(real, add(Vec::load(real), sub(real_real[j], imag_imag[j])));
    store(imag, add(Vec::load(imag), add(real_imag[j], imag_real[j])));
  }
}

/// The sum of eight lanes, neighbors first.
BDSM_ALWAYS_INLINE double sum_of_lanes(const double* x) noexcept BDSM_NONBLOCKING {
  Vec v[kVecs];
  for (int j = 0; j < kVecs; ++j) v[j] = Vec::load(x + j * kWidth);
  return simd::reduce_tree(v);
}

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

/// The strings' ends: each pushes points that there are, or, without a list, there are as many as points.
const char* invalid_inputs(const MicFilters::Spec& s) noexcept {
  if (s.inputs < 1) return "inputs";
  if (s.points < 1) return "points";
  if (s.point.empty()) return s.inputs == s.points ? nullptr : "inputs";
  if (s.point.size() != 4 * static_cast<std::size_t>(s.inputs)) return "point";
  if (s.point_weight.size() != s.point.size()) return "point_weight";
  for (const int p : s.point)
    if (p < 0 || p >= s.points) return "point";
  return nullptr;
}

/// The runs follow each other from the first point to the last, and no pattern reaches over their borders.
const char* invalid_patterns(const MicFilters::Spec& s) noexcept {
  if (s.run.size() < 2 || s.run.front() != 0 || s.run.back() != s.points) return "run";
  for (std::size_t r = 0; r + 1 < s.run.size(); ++r)
    if (s.run[r] >= s.run[r + 1]) return "run";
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
  if (s.split < 1 || s.split > kMostSplit) return "split";
  if (const char* const field = invalid_inputs(s)) return field;
  return invalid_patterns(s);
}

/// How many numbers, or other things, each array of the filters has.
struct MicFilters::Sizes {
  // The forces on their way.
  std::size_t in = 0;        ///< in_
  std::size_t turned = 0;    ///< turned_
  std::size_t on_point = 0;  ///< on_point_, 0 if the inputs are the points
  std::size_t feed = 0;      ///< feed_
  std::size_t feeds = 0;     ///< feed_input_ and feed_weight_: pairs of a point and an input that pushes it
  std::size_t runs = 0;      ///< run_
  std::size_t weights = 0;   ///< weight_
  std::size_t patterns = 0;  ///< number_
  std::size_t rings = 0;     ///< ring_
  std::size_t force = 0;     ///< force_
  // The filters and the store of sound.
  std::size_t tables = 0;  ///< state_
  std::size_t table = 0;   ///< table_
  std::size_t ramp = 0;    ///< ramp_
  std::size_t sound = 0;   ///< sound_
  std::size_t goals = 0;   ///< goal_
  int future = 0;          ///< future_, no array: how far beyond a round's first sample it writes
  /// ... and of one layer.
  struct OfLayer {
    std::size_t past = 0;    ///< Layer::past
    std::size_t sum = 0;     ///< Layer::sum
    std::size_t sound = 0;   ///< Layer::sound
    std::size_t work = 0;    ///< Layer::work
    std::size_t border = 0;  ///< Layer::border
  };
  std::array<OfLayer, MicPlan::kLayers> layer;  ///< each layer's
};

/// At most half of a block's rounds, and no more than it has transforms: a round has about as much to do with
/// one of the long transforms as with a round's share of the products. A layer with a single round does them
/// in prepare().
int MicFilters::turning_rounds(const MicLayer& cut, int rounds) noexcept {
  if (rounds == 1) return 0;
  return std::min({up(rounds, 2), cut.groups, rounds - 1});
}

/// The block itself, and the ticks that come in from its end to the round of its last transform.
int MicFilters::ring_ticks(const MicLayer& cut, int tick) noexcept {
  return cut.size / tick + turning_rounds(cut, cut.hop / tick);
}

/// Either a transform's spectrum and its own scratch, or the products' sums for all bins and voices.
std::size_t MicFilters::work_numbers(const MicLayer& cut, int voices) noexcept {
  const std::size_t transform = 2 * at(cut.all_bins() + cut.size) * at(kMicLanes);
  const std::size_t products = at(voices) * at(cut.most_bins()) * kPair;
  return std::max(transform, products);
}

/// Every size in one place, for required_bytes() and init() alike.
MicFilters::Sizes MicFilters::sizes(const Spec& s) noexcept {
  const MicPlan& plan = *s.plan;
  const int stride = up(s.inputs, kMicLanes) * kMicLanes, sets = up(2 * s.mics, kVoices);
  const std::size_t tick = at(plan.tick());
  Sizes z;
  // 1. The forces on their way to the patterns.
  z.in = 2 * tick * at(stride);
  z.turned = at(stride) * tick;
  if (!s.point.empty()) {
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
  z.rings = at(plan.layer(0).groups);
  // 2. The layers, the last one first: it has the longest blocks and takes the fewest groups, so the groups
  //    that it leaves to the layer before it need only that one's shorter rings.
  for (int j = MicPlan::kLayers - 1, done = 0; j >= 0; --j) {
    const MicLayer& cut = plan.layer(j);
    const int rounds = cut.hop / plan.tick(), multiplying = rounds - turning_rounds(cut, rounds);
    z.force += at(cut.groups - done) * 2 * at(ring_ticks(cut, plan.tick())) * tick * at(kMicLanes);
    done = cut.groups;
    Sizes::OfLayer& of = z.layer[at(j)];
    of.past = at(cut.parts) * at(cut.most_bins()) * at(cut.groups) * kPair;
    of.sum = at(sets) * 2 * at(cut.all_bins()) * at(kVoices);
    of.sound = at(sets) * at(cut.size) * at(kVoices);
    of.work = at(s.split) * work_numbers(cut, 2 * s.mics);
    of.border = at(multiplying * s.split + 1);
    // Its output ends at E - G + s (the file's overview); its last round begins at E + H, the first layer's
    // at E.
    const int end = cut.start - cut.guard, last_round = j == 0 ? 0 : cut.hop;
    z.future = std::max(z.future, end - last_round);
  }
  // 3. Tables and sound. Behind the present the store keeps what the longest delay reads, for sound that is
  //    taken a whole block of the host after it was made.
  z.tables = at(s.tables);
  z.table = z.tables * plan.numbers();
  z.ramp = static_cast<std::size_t>(plan.spec().sample_rate * kFade);
  const int back = GlidingDelay::reach(s.most_delay) + s.most_block + 2 * plan.tick();
  z.sound = at(s.mics) * std::bit_ceil(at(z.future + back));
  z.goals = at(up(s.most_block, plan.tick()) + 2) * at(s.mics);
  return z;
}

/// In the order in which they are used, more or less.
template <class Op>
void MicFilters::each_array(const Sizes& z, Op&& op) noexcept {
  op(in_, z.in), op(turned_, z.turned), op(on_point_, z.on_point);
  op(feed_, z.feed), op(feed_input_, z.feeds), op(feed_weight_, z.feeds);
  op(run_, z.runs), op(weight_, z.weights), op(number_, z.patterns), op(ring_, z.rings), op(force_, z.force);
  op(state_, z.tables), op(table_, z.table), op(ramp_, z.ramp), op(sound_, z.sound), op(goal_, z.goals);
  for (std::size_t j = 0; j < layer_.size(); ++j) {
    Layer& layer = layer_[j];
    const Sizes::OfLayer& of = z.layer[j];
    op(layer.past, of.past), op(layer.sum, of.sum), op(layer.sound, of.sound);
    op(layer.work, of.work), op(layer.border, of.border);
  }
}

/// The arrays, the transforms' tables and the one of the delays.
std::size_t MicFilters::required_bytes(const Spec& s) noexcept {
  if (invalid_field(s) != nullptr) return 0;
  std::size_t bytes = BetweenSamples::required_bytes();
  for (int j = 0; j < MicPlan::kLayers; ++j) bytes += RealFft<double>::required_bytes(s.plan->layer(j).size);
  MicFilters none;  // only the types of its arrays are asked for
  none.each_array(sizes(s), [&bytes]<class T>(const std::span<T>&, std::size_t n) noexcept {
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
  each_array(z, [&arena]<class T>(std::span<T>& x, std::size_t n) noexcept { x = arena.alloc<T>(n); });
  if (arena.failed()) return Status::out_of_memory;
  if (const Status e = between_.init(arena); e != Status::ok) return e;
  for (int j = 0; j < MicPlan::kLayers; ++j)
    if (const Status e = layer_[at(j)].fft.init(arena, s.plan->layer(j).size); e != Status::ok) return e;

  plan_ = s.plan, tick_ = plan_->tick(), numbers_ = plan_->numbers();
  inputs_ = s.inputs, stride_ = up(s.inputs, kMicLanes) * kMicLanes, points_ = s.points;
  mics_ = s.mics, tables_ = s.tables, split_ = s.split, most_delay_ = s.most_delay;
  mask_ = z.sound / at(mics_) - 1, future_ = z.future;
  goals_ = static_cast<int>(z.goals / at(mics_));

  if (!s.point.empty()) set_up_inputs(s);
  set_up_patterns(s);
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

/// For each point the inputs that push it, in their order: a point's sum then writes to one place only.
void MicFilters::set_up_inputs(const Spec& s) noexcept {
  int n = 0;
  for (int p = 0; p < points_; ++p) {
    feed_[at(p)] = n;
    for (int i = 0; i < 4 * inputs_; ++i) {
      if (s.point[at(i)] != p || s.point_weight[at(i)] == 0.0) continue;
      feed_input_[at(n)] = i / 4, feed_weight_[at(n)] = s.point_weight[at(i)];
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
    run = {s.run[r], s.run[r + 1] - s.run[r], 0, next_weight, place};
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

/// One after the other, each as long as the last layer that takes the group asks for: it has the longest
/// blocks.
void MicFilters::set_up_rings() noexcept {
  std::size_t place = 0;
  for (std::size_t g = 0; g < ring_.size(); ++g) {
    int j = MicPlan::kLayers - 1;
    while (plan_->layer(j).groups <= static_cast<int>(g)) --j;
    ring_[g] = {place, ring_ticks(plan_->layer(j), tick_)};
    place += 2 * at(ring_[g].ticks) * at(tick_ * kMicLanes);
  }
}

/// Bin k costs one product for each part that has it, so the low bins cost most. The stretches' borders lie
/// where each has its share of the products, to the nearest bin.
void MicFilters::set_up_layer(int j) noexcept {
  Layer& layer = layer_[at(j)];
  const MicLayer& cut = plan_->layer(j);
  layer.cut = &cut;
  layer.rounds = cut.hop / tick_;
  layer.turning = turning_rounds(cut, layer.rounds);
  const int stretches = static_cast<int>(layer.border.size()) - 1;
  const std::int64_t all = cut.before[at(cut.parts)];
  std::int64_t so_far = 0;
  int k = 0;
  for (int c = 0; c < stretches; ++c) {
    while (k < cut.most_bins() && so_far * stretches < all * c) {
      for (int p = 0; p < cut.parts && cut.bins[at(p)] > k; ++p) ++so_far;
      ++k;
    }
    layer.border[at(c)] = k;
  }
  layer.border[at(stretches)] = cut.most_bins();
}

/// Zero everywhere. Nothing is left to hear of any older table, so every layer goes over to the newest at
/// once.
void MicFilters::clear() noexcept BDSM_NONBLOCKING {
  for (std::span<double> x : {in_, force_, sound_}) std::fill(x.begin(), x.end(), 0.0);
  filled_ = writing_ = 0;
  round_ = taken_ = 0;
  for (Layer& layer : layer_) {
    for (std::span<double> x : {layer.past, layer.sum, layer.sound}) std::fill(x.begin(), x.end(), 0.0);
    layer.newest = layer.step = 0;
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
// The audio thread: samples in, samples out
// ===========================================================================================================

/// A copy, so that the rest can wait until the tick is full.
void MicFilters::put(const double* x) noexcept BDSM_NONBLOCKING {
  std::memcpy(&in_[at((writing_ * tick_ + filled_) * stride_)], x, at(inputs_) * sizeof(double));
  ++filled_;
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
  // 3. Every layer's next step. The first layer begins a block in every round, with this tick as its last. A
  //    later one begins when the round before had completed its input.
  for (std::size_t j = 0; j < layer_.size(); ++j) {
    Layer& layer = layer_[j];
    layer.step = j == 0 ? 0 : static_cast<int>((round_ - 1) % layer.rounds);
    if (layer.step > 0) continue;
    layer.end = j == 0 ? round_ : round_ - 1;
    layer.newest = (layer.newest + layer.cut->parts - 1) % layer.cut->parts;  // the oldest spectra give way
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

/// A block of the layer begins: fades that are over end, and where the microphone has a newer table, or has
/// been turned on or off, one begins.
void MicFilters::change_voices(Layer& layer) noexcept BDSM_NONBLOCKING {
  for (int m = 0; m < mics_; ++m) {
    Voice& v = layer.voice[at(m)];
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
// The pieces of a round
// ===========================================================================================================

/// The first layer's block ends with this very tick, so its transforms have to wait for the forces, and
/// everything else of it for the transforms. The later layers have nothing to prepare.
void MicFilters::prepare(int g) noexcept BDSM_NONBLOCKING {
  if (g > 0) return;
  if (!on_point_.empty()) onto_points();
  onto_patterns();
  Layer& first = layer_[0];
  for (int i = 0; i < first.cut->groups; ++i) transform(first, i, first.work.data());
}

/// In a layer's first rounds a unit takes every split-th transform of the round's share, later one of its
/// stretches of bins.
void MicFilters::unit(int p) noexcept BDSM_NONBLOCKING {
  const int j = p / split_, i = p % split_;
  Layer& layer = layer_[at(j)];
  double* const work = &layer.work[at(i) * (layer.work.size() / at(split_))];
  if (layer.step >= layer.turning) {
    multiply(j, (layer.step - layer.turning) * split_ + i, work);
    return;
  }
  const int first = share(layer.cut->groups, layer.step, layer.turning);
  const int end = share(layer.cut->groups, layer.step + 1, layer.turning);
  for (int g = first + i; g < end; g += split_) transform(layer, g, work);
}

/// Back into samples, when the block's last products are done: eight voices at a time, four microphones with
/// two tables each.
void MicFilters::finish(int g) noexcept BDSM_NONBLOCKING {
  Layer& layer = layer_[at(g)];
  if (layer.step + 1 < layer.rounds) return;
  const std::size_t bins = at(layer.cut->all_bins() * kVoices), samples = at(layer.cut->size * kVoices);
  constexpr int kMicsAtOnce = kVoices / 2;
  for (int first = 0; first < mics_; first += kMicsAtOnce) {
    bool heard = false;
    for (int m = first; m < std::min(mics_, first + kMicsAtOnce); ++m)
      heard = heard || layer.voice[at(m)].now != kNone || layer.voice[at(m)].next != kNone;
    if (!heard) continue;
    const std::size_t set = at(first / kMicsAtOnce);
    const double* const real = &layer.sum[2 * set * bins];
    layer.fft.inverse(real, real + bins, &layer.sound[set * samples], layer.work.data());
  }
}

/// Here and not in finish(), because several layers write to the same samples.
void MicFilters::join() noexcept BDSM_NONBLOCKING {
  for (Layer& layer : layer_)
    if (layer.step + 1 == layer.rounds) add_sound(layer);
}

/// The order that a thread alone needs; any other that keeps to the overview's rules gives the same.
void MicFilters::run() noexcept BDSM_NONBLOCKING {
  for (int g = 0; g < groups(); ++g) {
    prepare(g);
    for (int i = 0; i < split_; ++i) unit(g * split_ + i);
    finish(g);
  }
  join();
}

/// A layer's whole block, shared out over its rounds and units. A transform of n samples of eight signals
/// takes about 1.5 n log2(n) operations on eight numbers; a bin of a group takes four products a voice.
int MicFilters::cost_of(int p) const noexcept {
  const Layer& layer = layer_[at(p / split_)];
  const MicLayer& cut = *layer.cut;
  const double length = cut.size, transform = 1.5 * length * std::log2(length);
  const double inputs =
      layer.turning > 0 ? cut.groups * transform : 0.0;  // the first layer's are prepare()'s
  const double products = 2.0 * 4.0 * cut.groups * cut.before[at(cut.parts)];
  return std::max(1, static_cast<int>((inputs + products + transform) / (layer.rounds * split_)));
}

// -- Forces -------------------------------------------------------------------------------------------------

/// y(t) = sum over the inputs i that push the point of weight_i x_i(t), for each point and a tick of samples.
void MicFilters::onto_points() noexcept BDSM_NONBLOCKING {
  // 1. The inputs came sample by sample. Turned round, each input's samples lie side by side; eight by eight,
  //    so that neither side jumps from line to line of the memory.
  const double* const in = &in_[at((writing_ ^ 1) * tick_ * stride_)];
  for (int r = 0; r < stride_; r += kMicLanes)
    for (int t = 0; t < tick_; t += kMicLanes)
      for (int i = r; i < r + kMicLanes; ++i)
        for (int k = t; k < t + kMicLanes; ++k) turned_[at(i * tick_ + k)] = in[k * stride_ + i];
  // 2. The sums, 32 samples at a time: enough of them side by side to keep the processor busy.
  constexpr int kSamples = 32, kSums = kSamples / kWidth;
  for (int p = 0; p < points_; ++p)
    for (int t = 0; t < tick_; t += kSamples) {
      Vec sum[kSums];
      for (Vec& v : sum) v = Vec::zero();
      for (int e = feed_[at(p)]; e < feed_[at(p + 1)]; ++e) {
        const Vec weight = Vec::broadcast(feed_weight_[at(e)]);
        const double* const x = &turned_[at(feed_input_[at(e)] * tick_ + t)];
        for (int j = 0; j < kSums; ++j) sum[j] = fmadd(weight, Vec::load(x + j * kWidth), sum[j]);
      }
      for (int j = 0; j < kSums; ++j) store(&on_point_[at(p * tick_ + t + j * kWidth)], sum[j]);
    }
}

/// f_q(t) = sum over the points p of W_pq y_p(t), run by run, since a pattern moves the points of one run;
/// and each pattern to its lane of its group's ring.
void MicFilters::onto_patterns() noexcept BDSM_NONBLOCKING {
  // Without strings' ends the inputs are the points, and lie sample by sample as they came.
  const bool turned = !on_point_.empty();
  const double* const y = turned ? on_point_.data() : &in_[at((writing_ ^ 1) * tick_ * stride_)];
  const std::ptrdiff_t next_point = turned ? tick_ : 1, next_sample = turned ? 1 : stride_;
  const std::size_t tick_numbers = at(tick_ * kMicLanes);
  const auto slot = [&](const Ring& ring) noexcept BDSM_NONBLOCKING {  // this tick's place in the ring
    return &force_[ring.place + static_cast<std::size_t>((round_ - 1) % ring.ticks) * tick_numbers];
  };
  for (const Run& run : run_) {
    const double* weights = &weight_[run.weight];
    for (int first = 0; first < run.patterns; first += kMicLanes, weights += run.points * kMicLanes) {
      double* lane[kMicLanes];
      const int used = std::min(kMicLanes, run.patterns - first);
      for (int l = 0; l < used; ++l) {
        const int q = number_[run.place + at(first + l)];
        lane[l] = slot(ring_[at(q / kMicLanes)]) + q % kMicLanes;
      }
      for (int t = 0; t < tick_; t += kSamplesAtOnce) {
        double f[kSamplesAtOnce][kMicLanes];
        eight_patterns(y + run.point * next_point + t * next_sample, next_point, next_sample, weights,
                       run.points, f);
        for (int i = 0; i < kSamplesAtOnce; ++i)
          for (int l = 0; l < used; ++l) lane[l][(t + i) * kMicLanes] = f[i][l];
      }
    }
  }
  // The tick's second copy, a ring further on (the file's overview).
  for (const Ring& ring : ring_)
    std::memcpy(slot(ring) + at(ring.ticks) * tick_numbers, slot(ring), tick_numbers * sizeof(double));
}

// -- Transforms and products --------------------------------------------------------------------------------

/// As far up as any part of the layer needs them, into the slot of the block under way.
void MicFilters::transform(Layer& layer, int group, double* work) noexcept BDSM_NONBLOCKING {
  const MicLayer& cut = *layer.cut;
  const Ring& ring = ring_[at(group)];
  // The block's first tick. It may lie before the first sample: there the ring holds zeros.
  const std::int64_t first = layer.end - cut.size / tick_;
  const std::int64_t place = (first % ring.ticks + ring.ticks) % ring.ticks * tick_ * kMicLanes;
  double *const real = work, *const imag = real + cut.all_bins() * kMicLanes;
  layer.fft.forward(&force_[ring.place + static_cast<std::size_t>(place)], real, imag,
                    imag + cut.all_bins() * kMicLanes);
  const std::size_t row = at(cut.groups) * kPair;  // numbers of a bin, all groups
  double* to = &layer.past[at(layer.newest * cut.most_bins()) * row + at(group) * kPair];
  for (int k = 0; k < cut.most_bins(); ++k, to += row) {
    std::memcpy(to, real + k * kMicLanes, sizeof(double) * at(kMicLanes));
    std::memcpy(to + kMicLanes, imag + k * kMicLanes, sizeof(double) * at(kMicLanes));
  }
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
/// of a stretch and every voice v that is heard.
void MicFilters::multiply(int j, int stretch, double* work) noexcept BDSM_NONBLOCKING {
  Layer& layer = layer_[at(j)];
  const MicLayer& cut = *layer.cut;
  const int from = layer.border[at(stretch)], to = layer.border[at(stretch + 1)], bins = to - from;
  int voice[2 * kMostMics];
  const double* table[2 * kMostMics];
  const int voices = voices_of(layer, voice, table);
  // 1. Part after part, the newest block with the first part, into sums of eight lanes for each bin and each
  //    voice. All voices of a bin come together, so that its spectra are fetched once from far away.
  const std::ptrdiff_t row = cut.groups * kBin;  // numbers of a bin, all groups
  std::fill_n(work, bins * voices * kBin, 0.0);
  for (int p = 0; p < cut.parts; ++p) {
    const int end = std::min(to, cut.bins[at(p)]);
    if (end <= from) break;  // no later part reaches higher
    const int slot = (layer.newest + p) % cut.parts;
    const double* const x = &layer.past[at(slot * cut.most_bins() + from) * at(cut.groups) * kPair];
    const std::size_t h = plan_->at(j, p, from, 0);
    for (int k = 0; k < end - from; ++k)
      for (int v = 0; v < voices; ++v)
        add_products(table[v] + h + k * row, x + k * row, cut.groups, work + (k * voices + v) * kBin);
  }
  // 2. The lanes together, and every voice to its lane of the way back. The lanes of the others are silent.
  const std::size_t all = at(cut.all_bins() * kVoices), first = at(from * kVoices);
  for (std::size_t half = 0; half < layer.sum.size() / all; ++half)  // real and imaginary halves of each set
    std::fill_n(&layer.sum[half * all + first], bins * kVoices, 0.0);
  for (int v = 0; v < voices; ++v) {
    double* const real = &layer.sum[at(2 * (voice[v] / kVoices)) * all + first + at(voice[v] % kVoices)];
    double* const imag = real + all;
    for (int k = 0; k < bins; ++k) {
      const double* const lanes = work + (k * voices + v) * kBin;
      real[k * kVoices] = sum_of_lanes(lanes);
      imag[k * kVoices] = sum_of_lanes(lanes + kMicLanes);
    }
  }
}

// -- Sound --------------------------------------------------------------------------------------------------

/// The good part of the way back, H samples of it, to the samples where the file's overview puts them.
void MicFilters::add_sound(Layer& layer) noexcept BDSM_NONBLOCKING {
  const MicLayer& cut = *layer.cut;
  const std::int64_t due = layer.end * tick_ - cut.hop - cut.guard + cut.start;
  const int fade = static_cast<int>(ramp_.size());
  for (int m = 0; m < mics_; ++m) {
    Voice& v = layer.voice[at(m)];
    if (v.now == kNone && v.next == kNone) continue;
    const int set = 2 * m / kVoices, lane = 2 * m % kVoices;
    const double* const y = &layer.sound[at((set * cut.size + cut.hop + cut.guard) * kVoices + lane)];
    double* const stored = &sound_[at(m) * (mask_ + 1)];
    for (int i = 0; i < cut.hop; ++i) {
      double s = y[i * kVoices];
      if (v.fades) {
        // The lane of a voice without a table is silent, so this is also how a microphone comes and goes.
        const double weight = v.at + i < fade ? ramp_[at(v.at + i)] : 1.0;
        s = fmadd(weight, y[i * kVoices + 1] - s, s);
      }
      stored[static_cast<std::size_t>(due + i) & mask_] += s;
    }
    if (v.fades) v.at += cut.hop;
  }
}

}  // namespace bdsm::output
