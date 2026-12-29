// -- Output / MicTables: parts, their edges, and the modes' last ringing ------------------------------------
// OBJECT:    the making of a table, part by part, as mic_tables.hpp describes it.
// INVARIANT: that header's.
// ENFORCED:  that header's.
// SEE:       mic_tables.hpp (the method); mic_plan.hpp (the cut).

#include "bdsm/output/mic_tables.hpp"

#include <algorithm>
#include <array>
#include <cmath>

#include "bdsm/output/mic_vector.hpp"

namespace bdsm::output {

namespace {

constexpr double kPi = 3.14159265358979323846;
using Complex = std::complex<double>;

/// The last layer, whose numbers come from the modes.
constexpr int kLast = MicPlan::kLayers - 1;
/// A mode that has fallen by so many times e is heard no more: 120 dB.
constexpr double kSilent = 13.8;

/// The falling half cosine over `hop` samples: 1 at the start, 0 at the end.
double falling(int t, int hop) noexcept { return 0.5 + 0.5 * std::cos(kPi * (t + 0.5) / hop); }

/// The modified Bessel function of order 0, by its series.
double bessel(double x) noexcept {
  double term = 1.0, sum = 1.0;
  for (int k = 1; k < 60; ++k) term *= x * x / (4.0 * k * k), sum += term;
  return sum;
}

// ===========================================================================================================
// The edges of the bands
// ===========================================================================================================

/// The low pass of one edge: its weights for the sample itself and for those up to G to both sides.
class LowPass {
 public:
  static constexpr int kMostGuard = 1 << 11;  ///< G at 192 kHz and above

  /// Everything up to `top` [Hz] passes, and nothing beyond an edge of the plan's width above it.
  LowPass(double top, const MicLayer& layer, double rate) noexcept : guard_(layer.guard) {
    const double width = MicPlan::kEdge * rate / guard_;
    if (top + width >= 0.5 * rate) {  // all of it passes
      guard_ = 0, weight_[0] = 1.0;
      return;
    }
    // A sinc under Kaiser's window. beta is his rule for an edge that is 100 dB down, which with kEdge's
    // width takes G samples to both sides.
    const double middle = (top + 0.5 * width) / rate, beta = 0.1102 * (100.0 - 8.7), whole = bessel(beta);
    double sum = 0.0;
    for (int n = 0; n <= guard_; ++n) {
      const double u = static_cast<double>(n) / guard_;
      const double sinc = n == 0 ? 2.0 * middle : std::sin(2.0 * kPi * middle * n) / (kPi * n);
      weight_[static_cast<std::size_t>(n)] = sinc * bessel(beta * std::sqrt(1.0 - u * u)) / whole;
      sum += (n == 0 ? 1.0 : 2.0) * weight_[static_cast<std::size_t>(n)];
    }
    for (int n = 0; n <= guard_; ++n) weight_[static_cast<std::size_t>(n)] /= sum;
  }
  /// How much of bin k of a transform of `size` samples passes.
  [[nodiscard]] double at(int k, int size) const noexcept {
    // cos(n a) from the two before it, instead of a cosine for each.
    const double c = std::cos(2.0 * kPi * k / size);
    double before = 1.0, now = c, sum = weight_[0];
    for (int n = 1; n <= guard_; ++n) {
      sum += 2.0 * weight_[static_cast<std::size_t>(n)] * now;
      const double next = 2.0 * c * now - before;
      before = now, now = next;
    }
    return sum;
  }

 private:
  int guard_;                                  ///< G; 0 if everything passes
  std::array<double, kMostGuard + 1> weight_;  ///< the first G + 1 are used
};

/// Fills in a layer's edges: for each part and each of its bins what is heard here and on in the next part,
/// and what is only heard here.
void make_edges(const MicPlan& plan, int j, float* to) noexcept {
  const MicLayer& layer = plan.layer(j);
  const double rate = plan.spec().sample_rate;
  for (int p = 0; p < layer.parts; ++p) {
    const bool last = p + 1 == layer.parts;
    const LowPass here(plan.top_hz(j, p), layer, rate);
    const LowPass next(plan.top_hz(j, last ? p : p + 1), layer, rate);
    for (int k = 0; k < layer.bins[static_cast<std::size_t>(p)]; ++k, to += 2) {
      const double pass = here.at(k, layer.size);
      // After the last part there is nothing, and it fades out altogether; or the next layer holds the same
      // stretch and goes on, and then the whole part falls while that one rises.
      const double on = last ? (layer.meets ? pass : 0.0) : next.at(k, layer.size);
      to[0] = static_cast<float>(on), to[1] = static_cast<float>(pass - on);
    }
  }
}

// ===========================================================================================================
// The modes in the last layer
// ===========================================================================================================

/// The sums W of the overview for one mode or its conjugate and one bin, under four windows.
struct Windowed {
  Complex whole, falls;                ///< in a part like any other
  Complex whole_rising, falls_rising;  ///< in the first one, which rises where the layer before falls
};

/// Works them out for parts of `hop` samples, of which the first `rise` rise in the first part.
///
/// Each half cosine is 1/2 and two exponentials with 1/4: the falling one e^(+-i a (t + 1/2)) with a = pi /
/// hop, the rising one the same with b = pi / rise and the opposite sign. So a window times q^t is a few
/// terms (q e^(i c))^t, whose sums are known, with nine angles c = f a + r b, f and r from -1 to 1.
class Windows {
 public:
  /// The nine angles, and what each term weighs.
  Windows(int hop, int rise) noexcept {
    const double a = kPi / hop, b = kPi / rise;
    for (std::size_t i = 0; i < turn_.size(); ++i) {
      const int f = static_cast<int>(i / 3) - 1, r = static_cast<int>(i % 3) - 1;
      const double c = f * a + r * b, of_fall = f == 0 ? 0.5 : 0.25, of_rise = r == 0 ? 0.5 : -0.25;
      const Complex half = std::polar(1.0, 0.5 * c);
      turn_[i] = {f,
                  r,
                  half * half,
                  std::polar(1.0, c * rise),
                  std::polar(1.0, c * hop),
                  of_fall * of_rise * half,
                  of_fall * half,
                  of_rise * half};
    }
  }
  /// For q, and q to the powers `rise` and `hop`.
  [[nodiscard]] Windowed at(Complex q, Complex to_rise, Complex to_hop) const noexcept {
    Windowed w{};
    for (const Turn& c : turn_) {
      const Complex at_rise = to_rise * c.to_rise, over = 1.0 / (1.0 - q * c.once);
      const Complex first = (1.0 - at_rise) * over;  // the sum over the samples that rise
      w.falls_rising += c.both * first;
      if (c.fall == 0) w.whole_rising += c.rising * first;
      if (c.rise != 0) continue;
      const Complex rest = (at_rise - to_hop * c.to_hop) * over;  // and over those that come after
      w.falls += c.falling * (first + rest), w.falls_rising += c.falling * rest;
      if (c.fall == 0) w.whole = first + rest, w.whole_rising += rest;
    }
    return w;
  }

 private:
  /// One of the nine angles.
  struct Turn {
    int fall, rise;                 ///< f and r
    Complex once, to_rise, to_hop;  ///< e^(i c), and its powers
    Complex both;                   ///< the term's weight in the product of the two windows
    Complex falling, rising;        ///< and in each of them alone
  };
  std::array<Turn, 9> turn_;  ///< f = -1, 0, 1, and r = -1, 0, 1 for each
};

}  // namespace

// ===========================================================================================================
// Plan time
// ===========================================================================================================

/// How many there are of everything.
struct MicTables::Shape {
  int modes = 0;                             ///< that are heard in the last layer
  int patterns = 0;                          ///< that they move
  int bins = 0;                              ///< of the last layer's first part
  std::size_t edges[MicPlan::kLayers] = {};  ///< bins of all parts, for the layers whose bands are cut

  /// Counts. The board's modes rise, so those that the last layer can hold are the first ones.
  Shape(const MicPlan& plan, const MicModes& board) noexcept : patterns(8 * plan.layer(kLast).groups) {
    const MicLayer& last = plan.layer(kLast);
    bins = last.most_bins();
    const double top = plan.top_hz(kLast, 0) + MicPlan::kEdge * plan.spec().sample_rate / last.guard;
    while (modes < board.modes() && board.undamped(modes) < 2.0 * kPi * top) ++modes;
    for (int j = 0; j < MicPlan::kLayers; ++j) {
      const MicLayer& layer = plan.layer(j);
      if (layer.guard > 0)
        edges[j] = static_cast<std::size_t>(layer.before[static_cast<std::size_t>(layer.parts)]);
    }
  }
};

/// What init() fills in, for good.
struct MicTables::Tables {
  float* falling[MicPlan::kLayers];  ///< as falling_
  float* edge[MicPlan::kLayers];     ///< as edge_
  Complex* pole;                     ///< as pole_
  float *moves, *ring;               ///< as moves_ and ring_
};

/// The one list of what is taken from an arena: required_bytes() counts with it, init() takes with it.
MicTables::Tables MicTables::lay_out(Taker& taker, const MicPlan& plan, const Shape& s) noexcept {
  Tables t{};
  for (int j = 0; j < MicPlan::kLayers; ++j) {
    if (plan.layer(j).guard == 0) continue;
    t.falling[j] = taker.take<float>(static_cast<std::size_t>(plan.layer(j).hop));
    t.edge[j] = taker.take<float>(2 * s.edges[j]);
  }
  const auto modes = static_cast<std::size_t>(s.modes);
  t.pole = taker.take<Complex>(modes);
  t.moves = taker.take<float>(modes * static_cast<std::size_t>(s.patterns));
  t.ring = taker.take<float>(4 * static_cast<std::size_t>(s.bins) * modes * 4);
  for (int j = 0; j < kLast; ++j) taker.add(RealFft<float>::required_bytes(plan.layer(j).size));
  taker.add(BetweenSamples::required_bytes());
  return t;
}

/// For any piece.
struct MicTables::Scratch {
  float *x, *y;              ///< [sample][8]: a part, and the part as it falls
  float *re, *im;            ///< [bin][8]: the spectrum of x
  float *fall_re, *fall_im;  ///< and of y
  float* work;               ///< for the transforms
  float* between;            ///< [sample][16]: the weights of a read between two samples
  float *now_re, *now_im;    ///< [mode]: its A at the beginning of the part
  float *ring_re, *ring_im;  ///< [mode]: what each mode gives a bin
  std::size_t bytes;         ///< all of it

  /// Cuts `space`; a null pointer only counts the bytes. The third layer has the longest parts.
  Scratch(const MicTables& t, std::byte* space) noexcept {
    Carver c(space);
    const auto size = static_cast<std::size_t>(t.plan_->layer(kLast - 1).size),
               modes = static_cast<std::size_t>(t.modes_);
    x = c.take<float>(8 * size), y = c.take<float>(8 * size);
    for (float** const a : {&re, &im, &fall_re, &fall_im}) *a = c.take<float>(8 * (size / 2 + 1));
    work = c.take<float>(16 * size);
    between = c.take<float>(BetweenSamples::kTaps * size);
    for (float** const a : {&now_re, &now_im, &ring_re, &ring_im}) *a = c.take<float>(modes);
    bytes = c.used();
  }
};

/// lay_out() with a taker that takes nothing.
std::size_t MicTables::required_bytes(const MicPlan& plan, const MicModes& modes) noexcept {
  Taker count;
  MicTables().lay_out(count, plan, Shape(plan, modes));
  return count.bytes();
}

/// Up to the last sample that a layer before the last one reads, and one more: a read between two samples
/// goes beyond the first of them.
int MicTables::samples(const MicPlan& plan) noexcept {
  const int longer = plan.start() / 64;  // the plan's lengths against those at 48 kHz
  const double last =
      (plan.layer(kLast - 1).end() - plan.start() - kOnset * longer) * kMicRate / plan.spec().sample_rate;
  return static_cast<int>(std::ceil(last)) + 1;
}

/// The counts first, then the memory, then what the tables hold.
Status MicTables::init(Arena& arena, const MicPlan& plan, const MicModes& modes,
                       const MicOrder& order) noexcept {
  if (!plan.ready() || modes.missing() != nullptr) return Status::invalid_argument;
  for (int g = 0; g < plan.layer(kLast).groups; ++g) {
    const MicOrder::Group its = order[g];
    if (its.number >= (its.along ? modes.groups() - modes.others() : modes.others()))
      return Status::invalid_argument;
  }
  const Shape s(plan, modes);
  plan_ = &plan, order_ = order;
  slower_ = kMicRate / plan.spec().sample_rate;
  onset_ = plan.start() + kOnset * (plan.start() / 64);
  for (int j = 0; j < MicPlan::kLayers; ++j) parts_[j + 1] = parts_[j] + plan.layer(j).parts;
  modes_ = s.modes, groups_ = plan.layer(kLast).groups, bins_ = s.bins;
  Taker taker(arena);
  const Tables t = lay_out(taker, plan, s);
  for (int j = 0; j < kLast; ++j) {
    const Status made = fft_[j].init(arena, plan.layer(j).size);
    if (made != Status::ok) return made;
  }
  const Status made = between_.init(arena);
  if (made != Status::ok) return made;
  if (arena.failed()) return Status::out_of_memory;

  take_edges(plan, t);
  take_modes(plan, modes, t);
  scratch_ = Scratch(*this, nullptr).bytes;
  return Status::ok;
}

/// Layers with whole bands have neither.
void MicTables::take_edges(const MicPlan& plan, const Tables& t) noexcept {
  for (int j = 0; j < MicPlan::kLayers; ++j) {
    const MicLayer& layer = plan.layer(j);
    if (layer.guard == 0) continue;
    for (int i = 0; i < layer.hop; ++i) t.falling[j][i] = static_cast<float>(falling(i, layer.hop));
    make_edges(plan, j, t.edge[j]);
    falling_[j] = t.falling[j], edge_[j] = t.edge[j];
  }
}

/// How a mode moves the patterns, in the order of the filters' row. Then four sums for the mode and four for
/// its conjugate at each bin: in the first part, which rises where the layer before falls, and in any other;
/// as they are, and under a falling half cosine.
void MicTables::take_modes(const MicPlan& plan, const MicModes& modes, const Tables& t) noexcept {
  const MicLayer& last = plan.layer(kLast);
  const double rate = plan.spec().sample_rate;
  const std::size_t wide = static_cast<std::size_t>(modes_) * 4;
  const int hop = last.hop, rise = plan.layer(kLast - 1).hop;
  const Windows windows(hop, rise);
  for (int m = 0; m < modes_; ++m) {
    const auto i = static_cast<std::size_t>(m);
    t.pole[i] = modes.pole(m);
    float* move = t.moves + i * static_cast<std::size_t>(groups_) * 8;
    for (int g = 0; g < groups_; ++g) {
      const MicOrder::Group its = order_[g];
      const TableArray& from = its.along ? modes.along : modes.pattern;
      for (std::size_t l = 0; l < 8; ++l)
        *move++ = static_cast<float>(from.number(i, 8 * static_cast<std::size_t>(its.number) + l));
    }
    for (int other = 0; other < 2; ++other) {  // the mode, and its conjugate
      const Complex s_t = (other == 0 ? t.pole[i] : std::conj(t.pole[i])) / rate;
      const Complex once = std::exp(s_t), to_rise = std::exp(s_t * static_cast<double>(rise)),
                    to_hop = std::exp(s_t * static_cast<double>(hop));
      for (int k = 0; k < bins_; ++k) {
        const double back = -2.0 * kPi * k / last.size;
        const Windowed w = windows.at(once * std::polar(1.0, back), to_rise * std::polar(1.0, back * rise),
                                      to_hop * std::polar(1.0, back * hop));
        const Complex all[4] = {w.whole_rising, w.falls_rising, w.whole, w.falls};
        for (std::size_t n = 0; n < 4; ++n) {
          float* const to = t.ring +
                            (n * static_cast<std::size_t>(bins_) + static_cast<std::size_t>(k)) * wide +
                            4 * i + 2 * static_cast<std::size_t>(other);
          to[0] = static_cast<float>(all[n].real()), to[1] = static_cast<float>(all[n].imag());
        }
      }
    }
  }
  pole_ = t.pole, moves_ = t.moves, ring_ = t.ring;
}

// ===========================================================================================================
// One part
// ===========================================================================================================

/// Pieces are counted through all layers.
void MicTables::piece(int i, const MicResponse& r, std::span<double> table,
                      std::byte* scratch) const noexcept {
  Scratch s(*this, scratch);
  int j = 0;
  while (i >= parts_[j + 1]) ++j;
  if (j == kLast)
    from_modes(i - parts_[j], r, table, s);
  else
    from_response(j, i - parts_[j], r, table, s);
}

namespace {

/// A bin of one group of eight patterns to where the filters look for it, in double.
void put(double* to, Eight re, Eight im) noexcept {
  float lane[16];
  re.store(lane), im.store(lane + 8);
  for (int l = 0; l < 16; ++l) to[l] = static_cast<double>(lane[l]);
}

}  // namespace

/// The overview's formula with X and Y from two transforms, eight patterns at a time. A layer whose bands are
/// whole needs only X.
void MicTables::from_response(int j, int p, const MicResponse& r, std::span<double> table,
                              Scratch& s) const noexcept {
  constexpr int kTaps = BetweenSamples::kTaps, kEarlier = BetweenSamples::kBefore;
  const MicLayer& layer = plan_->layer(j);
  const int bins = layer.bins[static_cast<std::size_t>(p)], first = layer.start + p * layer.hop;
  const bool falls = layer.meets && p + 1 == layer.parts;  // while the next layer rises over the same stretch
  const std::ptrdiff_t wide = static_cast<std::ptrdiff_t>(r.groups) * 8;
  // 1. Where each sample of the part is read, and how.
  const bool between = slower_ != 1.0;
  if (between)
    for (int t = 0; t < layer.hop; ++t) {
      const double at = after(first + t);
      double w[kTaps];
      between_.weights(at - std::floor(at), w);
      for (int n = 0; n < kTaps; ++n) s.between[kTaps * t + n] = static_cast<float>(w[n] * slower_);
    }
  const auto read = [&](int t, int g) noexcept {
    const double at = after(first + t);
    const int whole = static_cast<int>(std::floor(at));
    const float* from = r.h + (whole + MicResponse::kBefore) * wide + 8 * g;
    if (!between) return whole < r.samples ? Eight::load(from) : Eight::zero();
    if (whole >= r.samples) return Eight::zero();
    from -= kEarlier * wide;
    Eight sum = Eight::zero();
    for (int n = 0; n < kTaps; ++n)
      sum = fmadd(Eight::of(s.between[kTaps * t + n]), Eight::load(from + n * wide), sum);
    return sum;
  };
  // 2. Group after group: the part, its spectrum, and that of its fall.
  const int others = r.groups - r.along;
  for (int g = 0; g < layer.groups; ++g) {
    const auto to = [&](int k) noexcept { return &table[plan_->at(j, p, k, g)]; };
    const MicOrder::Group its = order_[g];
    const int column = its.along ? others + its.number : its.number;  // where its responses stand
    if (its.number >= (its.along ? r.along : others)) {               // patterns that nobody has worked out
      for (int k = 0; k < bins; ++k) put(to(k), Eight::zero(), Eight::zero());
      continue;
    }
    for (int t = 0; t < layer.hop; ++t) {
      Eight x = read(t, column);
      if (falls) x = x * Eight::of(falling_[j][t]);
      x.store(s.x + 8 * t);
      if (layer.guard > 0) (x * Eight::of(falling_[j][t])).store(s.y + 8 * t);
    }
    std::fill(s.x + 8 * layer.hop, s.x + 8 * layer.size, 0.0F);
    fft_[j].forward(s.x, s.re, s.im, s.work);
    if (layer.guard == 0) {
      for (int k = 0; k < bins; ++k) put(to(k), Eight::load(s.re + 8 * k), Eight::load(s.im + 8 * k));
      continue;
    }
    std::fill(s.y + 8 * layer.hop, s.y + 8 * layer.size, 0.0F);
    fft_[j].forward(s.y, s.fall_re, s.fall_im, s.work);
    const float* const edge = edge_[j] + 2 * layer.before[static_cast<std::size_t>(p)];
    for (int k = 0; k < bins; ++k) {
      const Eight on = Eight::of(edge[2 * k]), here = Eight::of(edge[2 * k + 1]);
      put(to(k), fmadd(on, Eight::load(s.re + 8 * k), here * Eight::load(s.fall_re + 8 * k)),
          fmadd(on, Eight::load(s.im + 8 * k), here * Eight::load(s.fall_im + 8 * k)));
    }
  }
}

/// The same formula with X and Y as sums over the modes: no response is needed, and no transform.
void MicTables::from_modes(int p, const MicResponse& r, std::span<double> table, Scratch& s) const noexcept {
  const MicLayer& layer = plan_->layer(kLast);
  const double at_s = after(layer.start + p * layer.hop) / kMicRate;  // from the first sound to the part [s]
  // 1. The modes that still sound: up to the last one that has not fallen far enough. Their A at the part.
  int modes = modes_;
  while (modes > 0 && -pole_[modes - 1].real() * at_s > kSilent) --modes;
  for (int m = 0; m < modes; ++m) {
    const Complex a = r.ringing[m] * std::exp(pole_[m] * at_s) * slower_;
    s.now_re[m] = static_cast<float>(a.real()), s.now_im[m] = static_cast<float>(a.imag());
  }
  // 2. Bin after bin: what each mode gives it, and the sum over them.
  const std::size_t wide = static_cast<std::size_t>(modes_) * 4,
                    kind = p == 0 && plan_->layer(kLast - 1).meets ? 0 : 2;
  const float* const edge = edge_[kLast] + 2 * layer.before[static_cast<std::size_t>(p)];
  const std::ptrdiff_t patterns = static_cast<std::ptrdiff_t>(groups_) * 8;
  for (int k = 0; k < layer.bins[static_cast<std::size_t>(p)]; ++k) {
    const float *const whole = ring_ +
                               (kind * static_cast<std::size_t>(bins_) + static_cast<std::size_t>(k)) * wide,
                       *const falls = whole + static_cast<std::size_t>(bins_) * wide;
    const float on = edge[2 * k], here = edge[2 * k + 1];
    for (int m = 0; m < modes; ++m) {
      const float re = s.now_re[m], im = s.now_im[m];
      const float *const w = whole + 4 * m, *const f = falls + 4 * m;
      const float wr = on * w[0] + here * f[0], wi = on * w[1] + here * f[1];  // for A e^(s t)
      const float vr = on * w[2] + here * f[2], vi = on * w[3] + here * f[3];  // for its conjugate
      s.ring_re[m] = re * wr - im * wi + re * vr + im * vi;
      s.ring_im[m] = re * wi + im * wr + re * vi - im * vr;
    }
    for (int g = 0; g < layer.groups; ++g) {
      Eight sum_re = Eight::zero(), sum_im = Eight::zero();
      for (int m = 0; m < modes; ++m) {
        const Eight moves = Eight::load(moves_ + m * patterns + 8 * g);
        sum_re = fmadd(Eight::of(s.ring_re[m]), moves, sum_re),
        sum_im = fmadd(Eight::of(s.ring_im[m]), moves, sum_im);
      }
      put(&table[plan_->at(kLast, p, k, g)], sum_re, sum_im);
    }
  }
}

}  // namespace bdsm::output
