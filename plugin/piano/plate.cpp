// -- Plugin / Plate: its grid, its stiffness and its steps --------------------------------------------------
// OBJECT:    Plate (plate.hpp).
// INVARIANT: that header's.
// ENFORCED:  test: as plate.hpp says.
// SEE:       plate.hpp (the equation).

#include "plate.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <map>

namespace bdsm::plugin::piano {

namespace {

constexpr float kStep = 0.024F;    ///< between two points of the grid [m]
constexpr double kSlow = 5.7e-6;   ///< the square of how much slower than a real board's its time runs
constexpr float kLoss = 0.6F;      ///< c: it comes to rest within some seconds [1/s]
constexpr float kStrength = 5.2F;  ///< the strings' pull, against that of the picture's own scale
constexpr float kHigh = 1.2F;      ///< the picture's scale (plate.hpp, "How high") [m]
constexpr float kFlatten = 0.45F;  ///< and how much of the difference between soft and loud it takes away
constexpr float kQuiet = 3e-4F;    ///< below this motion the scale grows no more
constexpr float kForget = 0.9F;    ///< so fast it forgets a loud tone [1/s]
/// Where the grain runs in the piano's frame; the ribs run across it.
constexpr double kGrainX = 0.727, kGrainY = -0.678;

/// The product of two polynomials: how a direction's powers become those of x and y.
template <std::size_t N, std::size_t M>
std::array<double, N + M - 1> times(const std::array<double, N>& a, const std::array<double, M>& b) {
  std::array<double, N + M - 1> c{};
  for (std::size_t i = 0; i < N; ++i)
    for (std::size_t j = 0; j < M; ++j) c[i + j] += a[i] * b[j];
  return c;
}

}  // namespace

// ===========================================================================================================
// The grid
// ===========================================================================================================

/// With a margin of a few points around, so that no neighbor of a point on the board is missing. A string's
/// pull comes to the board through the bridge, which is stiff: it is spread over the places where the nine
/// keys on either side end, as far as 0.2 m, by a bell of 60 mm.
Plate::Plate(const GrandShape& piano) {
  float x0 = 1e9F, y0 = 1e9F;
  for (const Place& p : piano.edge) x0 = std::min(x0, p.x), y0 = std::min(y0, p.y);
  x0_ = x0 - 3.0F * kStep, y0_ = y0 - 3.0F * kStep;
  nx_ = static_cast<int>(std::ceil((piano.tail - x0_) / kStep)) + 4;
  ny_ = static_cast<int>(std::ceil((piano.broad - y0_) / kStep)) + 4;
  for (int j = 2; j < ny_ - 2; ++j)
    for (int i = 2; i < nx_ - 2; ++i)
      if (lies_within(piano.edge, {x0_ + static_cast<float>(i) * kStep, y0_ + static_cast<float>(j) * kStep}))
        points_.push_back(j * nx_ + i);
  const std::size_t all = static_cast<std::size_t>(nx_) * static_cast<std::size_t>(ny_);
  now_.assign(all, 0.0F), last_ = next_ = pull_ = now_;

  for (std::size_t k = 0; k < feet_.size(); ++k) feet_[k] = corner_of(piano.strings[k].bridge);
  for (int k = 0; k < kKeys; ++k) {
    const Place here = piano.strings[static_cast<std::size_t>(k)].bridge;
    std::map<int, float> shares;
    float sum = 0.0F;
    for (int j = std::max(0, k - 9); j <= std::min(kKeys - 1, k + 9); ++j) {
      const Place there = piano.strings[static_cast<std::size_t>(j)].bridge;
      const float far2 = (there.x - here.x) * (there.x - here.x) + (there.y - here.y) * (there.y - here.y);
      if (far2 > 0.04F) continue;  // the other bridge
      const float much = std::exp(-far2 / 0.0072F);
      const Corner& c = feet_[static_cast<std::size_t>(j)];
      const std::array<int, 4> points{c.point, c.point + 1, c.point + nx_, c.point + nx_ + 1};
      for (std::size_t i = 0; i < points.size(); ++i) shares[points[i]] += much * c.share[i];
      sum += much;
    }
    for (const auto& [point, share] : shares)
      bridge_[static_cast<std::size_t>(k)].push_back({point, share / sum});
  }
  make();
  rest();
}

/// The stiffness of a rib and the sheet above it together is that of a beam of two layers. Along x and y the
/// plate's three terms become five, C0 to C4: w_xxxx, w_xxxy, w_xxyy, w_xyyy, w_yyyy, each with the
/// well-known differences for it.
void Plate::make() {
  // Spruce, 9 mm: its stiffness along and across the grain and in shear [Pa], Poisson's ratio, its density.
  constexpr double kAlong = 11e9, kAcross = 0.8e9, kShear = 0.7e9, kPoisson = 0.33, kDensity = 412.0;
  constexpr double kThick = 0.009, kSheet = kThick * kThick * kThick / 12.0;
  // The ribs: a fifth of the board has one below it, on average 11.8 mm high.
  constexpr double kRibHigh = 0.0118, kRibShare = 0.208, kRib = 12e9, kRibDensity = 483.0;
  constexpr double kBridges = 1.6;  // [kg/m^2], as if they were spread over the board
  const double d1 = kAlong * kSheet / (1.0 - kPoisson * kPoisson * kAcross / kAlong);
  double d2 = d1 * kAcross / kAlong;
  const double twist = kPoisson * d2 + 2.0 * kShear * kSheet;
  const double sheet = kAcross * kThick, ribs = kRib * kRibHigh * kRibShare,
               apart = 0.5 * (kThick + kRibHigh);
  d2 += kRib * kRibHigh * kRibHigh * kRibHigh / 12.0 * kRibShare +
        sheet * ribs / (sheet + ribs) * apart * apart;
  const double kg = kDensity * kThick + kRibDensity * kRibHigh * kRibShare + kBridges;

  const std::array<double, 2> u{kGrainX, kGrainY}, v{-kGrainY, kGrainX};
  const auto uu = times(u, u), vv = times(v, v);
  const auto uuuu = times(uu, uu), uuvv = times(uu, vv), vvvv = times(vv, vv);
  std::array<double, 5> c{};
  for (std::size_t i = 0; i < c.size(); ++i)
    c[i] = (d1 * uuuu[i] + 2.0 * twist * uuvv[i] + d2 * vvvv[i]) / kg;

  const auto step = static_cast<double>(kStep);
  const double per = kSlow / (step * step * step * step);
  std::array<std::array<double, 5>, 5> sum{};  // by the row and the column, the point itself in the middle
  constexpr std::array<double, 5> kFourth{1, -4, 6, -4, 1}, kThird{-0.5, 1, 0, -1, 0.5};
  constexpr std::array<double, 5> kSecond{0, 1, -2, 1, 0}, kFirst{0, -0.5, 0, 0.5, 0};
  constexpr std::array<double, 5> kNone{0, 0, 1, 0, 0};
  const auto add = [&](double much, const std::array<double, 5>& x, const std::array<double, 5>& y) {
    for (std::size_t j = 0; j < 5; ++j)
      for (std::size_t i = 0; i < 5; ++i) sum[j][i] += much * per * x[i] * y[j];
  };
  add(c[0], kFourth, kNone), add(c[1], kThird, kFirst), add(c[2], kSecond, kSecond);
  add(c[3], kFirst, kThird), add(c[4], kNone, kFourth);
  around_.clear();
  for (int j = 0; j < 5; ++j)
    for (int i = 0; i < 5; ++i)
      if (const double much = sum[static_cast<std::size_t>(j)][static_cast<std::size_t>(i)]; much != 0.0)
        around_.push_back({(j - 2) * nx_ + i - 2, static_cast<float>(much)});
  // The most that the five differences can come to at once.
  fastest_ = static_cast<float>(
      std::sqrt(per * (16.0 * (c[0] + c[4] + std::abs(c[2])) + 2.6 * (std::abs(c[1]) + std::abs(c[3])))));
  light_ = static_cast<float>(6.2 / kg);
}

/// By what lies between the four of them.
Plate::Corner Plate::corner_of(Place p) const noexcept {
  const float u = std::clamp((p.x - x0_) / kStep, 0.0F, static_cast<float>(nx_ - 2));
  const float v = std::clamp((p.y - y0_) / kStep, 0.0F, static_cast<float>(ny_ - 2));
  const int i = static_cast<int>(u), j = static_cast<int>(v);
  const float a = u - static_cast<float>(i), b = v - static_cast<float>(j);
  return {j * nx_ + i, {(1.0F - a) * (1.0F - b), a * (1.0F - b), (1.0F - a) * b, a * b}};
}

/// Between four points of the plate in proportion. The tanh lets a small wave through as it is and holds a
/// large one under kHighest, so that nothing ever leaves the picture.
float Plate::height(const Corner& at) const noexcept {
  const auto w = [this](int point) { return now_[static_cast<std::size_t>(point)]; };
  const float high = scale_ * (w(at.point) * at.share[0] + w(at.point + 1) * at.share[1] +
                               w(at.point + nx_) * at.share[2] + w(at.point + nx_ + 1) * at.share[3]);
  return kHighest * std::tanh(high / kHighest);
}

// ===========================================================================================================
// Motion
// ===========================================================================================================

/// A round dent, some 40 mm to each side. A part of it was there a step ago already: the finger doesn't let
/// the board go at once.
void Plate::touch(Place p, float how) {
  for (int j = -3; j <= 3; ++j)
    for (int i = -3; i <= 3; ++i) {
      const Corner c = corner_of({p.x + static_cast<float>(i) * kStep, p.y + static_cast<float>(j) * kStep});
      const float much = how / scale_ * std::exp(-static_cast<float>(i * i + j * j) / 3.2F);
      const std::array<int, 4> points{c.point, c.point + 1, c.point + nx_, c.point + nx_ + 1};
      for (std::size_t n = 0; n < points.size(); ++n) {
        const auto point = static_cast<std::size_t>(points[n]);
        now_[point] += much * c.share[n], last_[point] += 0.2F * much * c.share[n];
      }
    }
  // Beyond the edge nothing moves, wherever the finger is.
  std::vector<float> held(now_.size(), 0.0F), before = held;
  for (const int point : points_) {
    const auto n = static_cast<std::size_t>(point);
    held[n] = now_[n], before[n] = last_[n];
  }
  now_.swap(held), last_.swap(before);
  moves_ = true;
}

/// The usual step for a swing with losses: the next place from this one, the last one and the force. It is
/// stable while a step is shorter than 2 / fastest_ (the overview's INVARIANT); here it is 1.7 at most. If so
/// many steps would be too many for one picture, the board runs a little slower for once.
void Plate::step(const StringMotion& strings, float dt_s) {
  if (!moves_ && !strings.moves()) return;
  const int steps = std::clamp(static_cast<int>(std::ceil(dt_s * fastest_ / 1.7F)), 1, 14);
  const float h = std::min(dt_s / static_cast<float>(steps), 1.7F / fastest_);
  const float a = 2.0F / (1.0F + kLoss * h), b = (1.0F - kLoss * h) / (1.0F + kLoss * h);
  const float g = h * h / (1.0F + kLoss * h);
  std::fill(pull_.begin(), pull_.end(), 0.0F);
  for (int k = 0; k < kKeys; ++k) {
    const float pull = kStrength * light_ * strings.pull(k);
    if (pull == 0.0F) continue;
    for (const Foot& f : bridge_[static_cast<std::size_t>(k)])
      pull_[static_cast<std::size_t>(f.point)] += pull * f.share;
  }
  const std::size_t neighbors = around_.size();
  for (int s = 0; s < steps; ++s) {
    const float* const now = now_.data();
    for (const int point : points_) {
      const float* const w = now + point;
      float stiff = 0.0F;
      for (std::size_t i = 0; i < neighbors; ++i) stiff += around_[i].much * w[around_[i].step];
      const auto n = static_cast<std::size_t>(point);
      next_[n] = a * now_[n] - b * last_[n] - g * (stiff - pull_[n]);
    }
    last_.swap(now_), now_.swap(next_);
  }
  float squares = 0.0F;
  for (const int point : points_)
    squares += now_[static_cast<std::size_t>(point)] * now_[static_cast<std::size_t>(point)];
  const float rms = std::sqrt(squares / static_cast<float>(std::max<std::size_t>(1, points_.size())));
  if (!std::isfinite(rms)) return rest();
  rms_ = std::max(rms, rms_ * std::exp(-kForget * dt_s));
  scale_ = kHigh * std::pow(std::max(rms_, kQuiet), -kFlatten);
  moves_ = strings.moves() || rms * scale_ > 1e-4F;
  if (!moves_) rest();
}

/// Flat, and as sensitive as after a long silence.
void Plate::rest() {
  for (std::vector<float>* const w : {&now_, &last_, &next_}) std::fill(w->begin(), w->end(), 0.0F);
  rms_ = 0.0F, scale_ = kHigh * std::pow(kQuiet, -kFlatten), moves_ = false;
}

}  // namespace bdsm::plugin::piano
