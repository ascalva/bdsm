// -- Plugin / Figures: how the four are drawn ---------------------------------------------------------------
// OBJECT:    the figures of figures.hpp, and Figure::say() (scene.hpp).
// INVARIANT: that header's.
// ENFORCED:  test: as figures.hpp says.
// SEE:       figures.hpp (what each of them shows).

#include "figures.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <numbers>

#include "look.hpp"

namespace bdsm::plugin::piano {

namespace {

constexpr float kPi = std::numbers::pi_v<float>;
constexpr float kTurn = 2.0F * kPi;

/// The way from a to b, t = 0 to 1.
float mix(float a, float b, float t) { return a + (b - a) * t; }
/// An index as C++'s arrays want it.
constexpr std::size_t at(int i) { return static_cast<std::size_t>(i); }
/// The size of the picture [pt].
Spot size_of(const Canvas& on) {
  return {static_cast<float>(on.width()) / on.scale(), static_cast<float>(on.height()) / on.scale()};
}

/// The waves of a string's partials from one end to the other: sin(p pi x) at 257 places.
constexpr int kPlaces = 256;
/// sin(p pi x) for every partial that is drawn, at places along the string. Made once: every string that
/// sounds needs all of them in every picture.
const std::array<std::array<float, kPlaces + 1>, StringMotion::kDrawn>& waves() {
  static const auto kWaves = [] {
    std::array<std::array<float, kPlaces + 1>, StringMotion::kDrawn> w{};
    for (std::size_t p = 0; p < w.size(); ++p)
      for (std::size_t i = 0; i < w[p].size(); ++i)
        w[p][i] = std::sin(static_cast<float>(p + 1) * kPi * static_cast<float>(i) / kPlaces);
    return w;
  }();
  return kWaves;
}

}  // namespace

/// A word of Menlo's is so many letters long; a note's name is one or two broader ones.
void Figure::say(Canvas& on, std::vector<Word>& words, const Word& word) {
  constexpr float kLetter = 0.602F * kLetters;  // Menlo's width at that size
  const float wide = (word.note ? 14.0F : kLetter) * static_cast<float>(word.text.length()) + 8.0F;
  const bool around = word.where.testFlags(juce::Justification::horizontallyCentred);
  on.box({word.at.x - (around ? 0.5F * wide : 4.0F), word.at.y - 12.0F}, wide, 16.0F, 0.0F);
  words.push_back(word);
}

// ===========================================================================================================
// Strings
// ===========================================================================================================

/// From the front, the lowest string, to the back, each behind the ones before. The swings of a soft tone are
/// drawn larger than in the ratio to a loud one's, and none higher than thirteen strings.
void StringFigure::draw(Canvas& on, const Scene& scene, std::vector<Word>& words) {
  const Spot all = size_of(on);
  piano_ = scene.piano;
  top_ = 44.0F, step_ = (all.y - top_ - 12.0F) / 87.0F, middle_ = 0.5F * all.x;
  scale_ = (all.x - 56.0F) / piano_->longest;
  front_.begin(on.width(), on.scale());
  const StringMotion& strings = *scene.strings;
  for (int k = 0; k < kKeys; ++k) {
    const float y = top_ + static_cast<float>(87 - k) * step_, loud = strings.loud(k);
    const float half = std::max(5.0F, 0.5F * piano_->strings[at(k)].long_m * scale_), left = middle_ - half;
    line_.clear();
    line_.push_back({left, y});
    if (loud > 0.004F) {
      const int n = std::clamp(juce::roundToInt(0.5F * half), 10, 190);
      const float tall = step_ * 2.9F * std::pow(std::max(loud, 0.03F), -0.38F), most = 13.0F * step_;
      for (int i = 1; i < n; ++i) {
        const auto place = static_cast<std::size_t>(i * kPlaces / n);
        float sum = 0.0F, squares = 0.0F;
        for (int p = 0; p < StringMotion::kDrawn; ++p) {
          const float size = strings.size(k, p);
          if (size == 0.0F) continue;
          // The higher partials, which swing less far, a little more than they are, or nobody would see them.
          const float wave = waves()[at(p)][place] * std::pow(static_cast<float>(p + 1), 0.55F);
          sum += strings.swing(k, p) * wave, squares += size * size * wave * wave;
        }
        const float up = std::max(0.0F, tall * (std::sqrt(squares) + sum));
        line_.push_back({left + 2.0F * half * static_cast<float>(i) / static_cast<float>(n),
                         y - most * std::tanh(up / most)});
      }
    }
    line_.push_back({middle_ + half, y});
    const float bright = std::sqrt(std::min(1.0F, loud / 0.7F));
    const float wide = 0.9F + 0.6F * std::pow(std::min(1.0F, 1.3F * loud), 0.7F);
    on.line(line_, {k == scene.over ? 1.0F : 0.34F + 0.66F * bright, wide}, false, &front_);
    const Spot struck{left + 2.0F * half * scene.struck_at[at(k)], y + 0.5F};
    const int column = std::clamp(static_cast<int>(struck.x * on.scale()), 0, on.width() - 1);
    if (front_.seen(column, static_cast<int>(struck.y * on.scale())) > 0.5F)
      on.disc(struck, 0.9F + 2.6F * strings.flash(k), 0.55F + 0.45F * strings.flash(k));
    front_.raise(line_, 0.0F);
  }
  words.push_back({"C8", {middle_ + 16.0F, top_ + 4.0F}, 0.58F});
  words.push_back({"A0", {middle_ + 0.5F * piano_->strings[0].long_m * scale_ + 8.0F, all.y - 8.0F}, 0.58F});
}

/// 12 points more than the string at either end, and a short one counts as 10 points long: else nobody would
/// ever hit the highest ones.
bool StringFigure::on_string(int k, Spot p) const {
  if (piano_ == nullptr) return false;
  const float half = std::max(5.0F, 0.5F * piano_->strings[at(k)].long_m * scale_);
  return std::abs(p.x - middle_) < half + 12.0F;
}

/// The nearest one in height, if it reaches that far to the side.
int StringFigure::key_at(Spot p) const {
  const int k = juce::roundToInt(key_height(p));
  return k >= 0 && k < kKeys && on_string(k, p) ? k : -1;
}

// ===========================================================================================================
// Hammers
// ===========================================================================================================

/// How long felt and string touch [s] (figures.hpp).
static float contact_s(int key, float speed_mps) {
  return 0.0042F * std::exp(-static_cast<float>(key) / 48.0F) * std::pow(0.5F * speed_mps, -0.2F);
}

/// The direction of a key's ray, clockwise from the right as angles go on a screen [rad]: from the top down,
/// the even keys on the right side and the odd ones on the left.
static float ray_of(int key) {
  return -0.5F * kPi + (key % 2 == 1 ? -1.0F : 1.0F) * kPi * (static_cast<float>(key) + 0.5F) / 88.0F;
}

/// A key that has just been struck shows that stroke, the others one at six tenths of the velocities. A disc
/// runs along a fresh ray from its beginning to its end.
void HammerFigure::draw(Canvas& on, const Scene& scene, std::vector<Word>& words) {
  const Spot all = size_of(on);
  const float outer = 0.5F * std::min(all.x, all.y) - 10.0F;
  middle_ = {0.5F * all.x, 0.5F * all.y}, inner_ = 0.34F * outer;
  const float per_ms = (outer - inner_) / 5.0F;
  for (int ms = 1; ms <= 5; ++ms) on.circle(middle_, inner_ + static_cast<float>(ms) * per_ms, {0.13F, 1.0F});
  for (int ms = 1; ms <= 5; ++ms)
    say(on, words,
        {juce::String(ms) + " ms",
         {middle_.x, middle_.y + inner_ + static_cast<float>(ms) * per_ms + 4.0F},
         0.5F,
         false,
         juce::Justification::horizontallyCentred});

  const StringMotion& strings = *scene.strings;
  since_s_ += scene.step_s;
  for (int k = kKeys - 1; k >= 0; --k) {
    const float flash = strings.flash(k);
    if (flash > flashed_[at(k)]) last_ = k, since_s_ = 0.0F;
    flashed_[at(k)] = flash;
    const bool fresh = flash > 0.02F;
    const float v = fresh ? strings.speed_mps(k) : scene.speed_at(0.6F);
    const float ms = 1000.0F * contact_s(k, std::max(0.05F, v));
    const float push = scene.hammer_kg[at(k)] * v / (0.001F * ms);  // [N], as if it were even
    const float dx = std::cos(ray_of(k)), dy = std::sin(ray_of(k));
    const float reach = std::min(ms * per_ms, outer - inner_);
    const float broad = std::clamp(0.28F * push, 0.5F, 5.4F) * all.y / 540.0F;
    line_.clear();
    constexpr int kPieces = 14;
    for (const int side : {1, -1})
      for (int i = 0; i <= kPieces; ++i) {
        const float u = static_cast<float>(side > 0 ? i : kPieces - i) / kPieces, r = inner_ + reach * u;
        const float up = std::max(0.0F, std::sin(kPi * std::pow(u, 0.85F)));
        const float b = static_cast<float>(side) * broad * std::pow(up, 1.4F);
        line_.push_back({middle_.x + dx * r - dy * b, middle_.y + dy * r + dx * b});
      }
    on.shape(line_);
    on.fill(fresh ? std::pow(flash, 0.7F) : 0.0F);
    on.line(line_, {k == scene.over ? 1.0F : fresh ? 0.62F + 0.38F * flash : 0.6F, 1.0F}, true);
    if (fresh) {
      const float r = inner_ + reach * std::clamp(1.9F * (1.0F - flash), 0.0F, 1.0F);
      on.disc({middle_.x + dx * r, middle_.y + dy * r}, 1.2F + 2.2F * flash, 1.0F);
    }
  }
  draw_eye(on, scene);
}

/// The two lids are the felt's two ways. The iris looks at the pointer, or about.
void HammerFigure::draw_eye(Canvas& on, const Scene& scene) {
  const StringMotion& strings = *scene.strings;
  const float speed = strings.speed_mps(last_) > 0.0F ? strings.speed_mps(last_) : 2.0F;
  const float a = 0.74F * inner_, open = a * std::clamp(0.30F + 0.11F * speed, 0.22F, 0.74F);
  const auto lid = [open](float u) {
    const float arch = std::sin(kPi * std::pow(std::clamp(u, 0.0F, 1.0F), 0.92F));
    return open * std::pow(std::max(0.0F, arch), 1.35F);
  };
  const auto lid_at = [&](float x) { return lid((x - middle_.x + a) / (2.0F * a)); };
  for (const float way : {-1.0F, 1.0F}) {
    line_.clear();
    for (int i = 0; i <= 40; ++i) {
      const float u = static_cast<float>(i) / 40.0F;
      line_.push_back({middle_.x - a + 2.0F * a * u, middle_.y + way * lid(u)});
    }
    on.line(line_, {0.95F, 1.3F});
  }

  Spot look{0.25F * std::sin(0.4F * scene.time_s), 0.0F};
  if (scene.hand) {
    const float x = scene.hand->x - middle_.x, y = scene.hand->y - middle_.y;
    const float far = std::max(1.0F, std::hypot(x, y)), much = std::min(1.0F, far / 160.0F);
    look = {much * x / far, much * y / far};
  }
  const Spot eye{middle_.x + 0.42F * a * look.x, middle_.y + 0.3F * open * look.y};
  const float iris = std::min(0.82F * open, 0.36F * a);
  const auto inside = [&](Spot p) { return std::abs(p.y - middle_.y) < lid_at(p.x); };
  for (int i = 0; i < 40; ++i) {
    const float b = static_cast<float>(i) / 40.0F * kTurn;
    const float r = iris * (0.52F + 0.06F * std::sin(2.4F * static_cast<float>(i)));
    const float c = std::cos(b), s = std::sin(b);
    const std::array<Spot, 2> spoke{{{eye.x + c * r, eye.y + s * r}, {eye.x + c * iris, eye.y + s * iris}}};
    on.line_where(spoke, {0.5F, 1.0F}, inside);
  }
  line_.clear();
  for (int i = 0; i <= 72; ++i) {
    const float b = static_cast<float>(i) / 72.0F * kTurn;
    line_.push_back({eye.x + iris * std::cos(b), eye.y + iris * std::sin(b)});
  }
  on.line_where(line_, {0.9F, 1.0F}, inside);
  const float pupil = iris * (0.3F + 0.16F * strings.flash(last_));
  line_.clear();
  for (int i = 0; i < 40; ++i) {
    const float b = static_cast<float>(i) / 40.0F * kTurn, x = eye.x + pupil * std::cos(b);
    const float up = lid_at(x);
    line_.push_back({x, std::clamp(eye.y + pupil * std::sin(b), middle_.y - up, middle_.y + up)});
  }
  on.shape(line_);
  on.fill(1.0F);

  // The last stroke runs once round the loop: in along the upper lid, back along the lower one.
  const float run = since_s_ / 0.6F;
  if (run < 2.0F) {
    const float u = run < 1.0F ? run : 2.0F - run;
    on.disc({middle_.x - a + 2.0F * a * u, middle_.y + (run < 1.0F ? -1.0F : 1.0F) * lid(u)}, 3.0F, 1.0F);
  }
}

/// The ray whose direction is nearest, from where the rays begin outward: they are thin, and there is nothing
/// else to hit.
int HammerFigure::key_at(Spot p) const {
  const float dx = p.x - middle_.x, dy = p.y - middle_.y;
  if (!(std::hypot(dx, dy) > inner_)) return -1;
  const float hand = std::atan2(dy, dx);
  const auto beside = [hand](int k) { return std::abs(std::remainder(hand - ray_of(k), kTurn)); };
  int nearest = 0;
  for (int k = 1; k < kKeys; ++k)
    if (beside(k) < beside(nearest)) nearest = k;
  return nearest;
}

// ===========================================================================================================
// Dampers
// ===========================================================================================================

/// The rates at which a tone falls, for a fall by 60 dB in the time t it is 6.9 / t. Without its damper a key
/// rings some 34 s in the bass and 1.5 s at the top; with it, by so much more the stronger the felt is and
/// the faster it falls. Roughly: the engine's strings each have their own.
void DamperFigure::draw(Canvas& on, const Scene& scene, std::vector<Word>&) {
  const Spot all = size_of(on);
  radius_ = 0.5F * std::min(all.x, all.y) - 12.0F, middle_ = {0.5F * all.x, 0.5F * all.y};
  on.circle(middle_, radius_, {0.2F, 1.0F});
  front_.begin(on.width(), on.scale());
  const auto lift = static_cast<float>(scene.lift.lift(static_cast<double>(scene.pedal)));
  const float quick = 1.0F / std::max(0.4F, std::pow(scene.damper_fall_s / 0.055F, 0.6F));
  constexpr float kLeastS = 0.25F;  // the left edge
  for (int k = 0; k < kKeys; ++k) {
    const float part = static_cast<float>(k) / 87.0F;
    const float y = middle_.y + 0.985F * radius_ * (1.0F - 2.0F * (static_cast<float>(k) + 0.5F) / 88.0F);
    const float off = y - middle_.y, half = std::sqrt(std::max(1.0F, radius_ * radius_ - off * off));
    const float left = middle_.x - half, up = scene.damped[at(k)] ? lift : 1.0F;
    const float free_s = 34.0F * std::exp(-static_cast<float>(k) / 28.0F);
    const float rate = 6.9F / free_s + (1.0F - up) * (5.0F + 16.0F * part) * scene.damper_strength * quick;
    const float lit = std::clamp(std::log(6.9F / rate / kLeastS) / std::log(free_s / kLeastS), 0.06F, 1.0F);
    const float end = left + 2.0F * half * lit, loud = std::min(1.2F, scene.strings->loud(k));
    const float tall = 0.8F + 5.6F * loud, wave = kTurn / mix(96.0F, 15.0F, std::pow(part, 0.7F));
    const float speed = mix(1.6F, 5.0F, part), fade = lit < 0.999F ? std::min(26.0F, 0.5F * half) : 14.0F;
    line_.clear();
    line_.push_back({left, y});
    const int n = std::clamp(juce::roundToInt(half * lit / 1.6F), 6, 230);
    for (int i = 1; i < n; ++i) {
      const float x = left + (end - left) * static_cast<float>(i) / static_cast<float>(n);
      const float edge = std::min(1.0F, (x - left) / 14.0F) * std::min(1.0F, (end - x) / fade);
      line_.push_back({x, y - tall * edge * (1.0F + std::sin((x - left) * wave - scene.time_s * speed))});
    }
    line_.push_back({end, y});
    const float bright = 0.56F + 0.44F * std::min(1.0F, std::pow(loud, 0.6F));
    on.line(line_, {k == scene.over ? 1.0F : bright, 0.95F + 0.5F * loud}, false, &front_);
    if (lit < 0.995F) {
      const std::array<Spot, 2> rest{{{end, y}, {middle_.x + half, y}}};
      on.line(rest, {0.17F, 1.0F}, false, &front_);
    }
    front_.raise(line_, 0.0F);
  }
  const float x = middle_.x - radius_ + 2.0F * radius_ * scene.pedal, foot = middle_.y + radius_;
  const std::array<Spot, 2> mark{{{x, foot + 2.0F}, {x, foot + 10.0F}}};
  on.line(mark, {0.75F, 1.0F});
}

/// By the height alone: each line goes all the way across.
int DamperFigure::key_at(Spot p) const {
  if (std::hypot(p.x - middle_.x, p.y - middle_.y) >= radius_) return -1;
  const float up = 1.0F - (p.y - middle_.y) / (0.985F * radius_);
  return std::clamp(juce::roundToInt(up * 44.0F - 0.5F), 0, kKeys - 1);
}
/// By the way across alone: the bright part of the circle follows the hand.
float DamperFigure::pedal_at(Spot p) const {
  return std::clamp((p.x - middle_.x + radius_) / (2.0F * radius_), 0.0F, 1.0F);
}

// ===========================================================================================================
// Tuning
// ===========================================================================================================

/// A fifth beats as often as its third harmonic below and its second one above differ, in the octave around
/// the middle of the keys; not more than seven times a second in the picture. How far its line swings shows
/// how far it is from pure.
void TuningFigure::draw(Canvas& on, const Scene& scene, std::vector<Word>& words) {
  static constexpr std::array<const char*, 12> kNames{
      "C", "C\xe2\x99\xaf", "D", "E\xe2\x99\xad", "E", "F", "F\xe2\x99\xaf",
      "G", "G\xe2\x99\xaf", "A", "B\xe2\x99\xad", "B"};
  const Spot all = size_of(on);
  const float outer = 0.5F * std::min(all.x, all.y) - 28.0F, r = 0.855F * outer;
  middle_ = {0.5F * all.x, 0.5F * all.y};
  const auto there = [this](float turn, float radius) {
    const float a = kTurn * turn - 0.5F * kPi;
    return Spot{middle_.x + radius * std::cos(a), middle_.y + radius * std::sin(a)};
  };
  for (std::size_t n = 0; n < notes_.size(); ++n) notes_[n] = there(scene.cents[n] / 1200.0F, r);

  // How loud each note is, in whatever octave; what only rings along doesn't count.
  std::array<float, 12> loud{};
  for (int k = 0; k < kKeys; ++k) {
    const float l = scene.strings->loud(k);
    if (l > 0.01F && (scene.held[at(k)] || scene.strings->flash(k) > 0.02F || scene.pedal > 0.5F)) {
      float& most = loud[at((k + 9) % 12)];
      most = std::max(most, std::sqrt(std::min(1.0F, 1.6F * l)));
    }
  }
  on.circle(middle_, outer, {0.2F, 1.0F});
  on.circle(middle_, r, {0.36F, 1.0F});
  for (int i = 0; i < 120; ++i) {  // every ten cents
    const float turn = static_cast<float>(i) / 120.0F, in = i % 10 == 0 ? 10.0F : i % 5 == 0 ? 6.0F : 3.0F;
    const std::array<Spot, 2> mark{{there(turn, outer), there(turn, outer - in)}};
    on.line(mark, {0.4F, 1.0F});
  }

  const float loudest = *std::max_element(loud.begin(), loud.end());
  std::vector<std::size_t> chord;
  for (std::size_t n = 0; n < loud.size(); ++n)
    if (loud[n] > 0.12F && loud[n] > 0.5F * loudest) chord.push_back(n);
  std::sort(chord.begin(), chord.end(),
            [&](std::size_t a, std::size_t b) { return scene.cents[a] < scene.cents[b]; });
  if (chord.size() > 2) {
    line_.clear();
    for (const std::size_t n : chord) line_.push_back(notes_[n]);
    on.shape(line_);
    on.fill(0.04F + 0.3F / static_cast<float>(chord.size()) * loudest);
  }

  /// How far the step from note n up to note m is from a pure one [cent].
  const auto off = [&](std::size_t n, std::size_t m, float pure) {
    return std::fmod(scene.cents[m] - scene.cents[n] + 2400.0F, 1200.0F) - pure;
  };
  for (std::size_t n = 0; n < 12; ++n) {
    const std::size_t third = (n + 4) % 12;
    const float pure = std::max(0.0F, 1.0F - std::abs(off(n, third, 386.314F)) / 9.0F);
    const std::array<Spot, 2> line{{notes_[n], notes_[third]}};
    on.line(line, {0.13F + 0.55F * pure, 1.0F});
  }
  for (std::size_t n = 0; n < 12; ++n) {
    const std::size_t fifth = (n + 7) % 12;
    const float d = off(n, fifth, 701.955F), both = std::min(loud[n], loud[fifth]);
    const float low_hz =
        0.5F * scene.a4_hz * std::exp2(std::fmod(scene.cents[n] / 100.0F + 3.0F, 12.0F) / 12.0F);
    const float beats_hz = std::min(7.0F, 3.0F * low_hz * std::abs(std::exp2(d / 1200.0F) - 1.0F));
    phase_[n] = std::fmod(phase_[n] + kTurn * beats_hz * scene.step_s, kTurn);
    const Spot a = notes_[n], b = notes_[fifth];
    const float far = std::max(1.0F, std::hypot(b.x - a.x, b.y - a.y));
    const Spot across{-(b.y - a.y) / far, (b.x - a.x) / far};
    const float broad =
        0.078F * outer * std::pow(std::min(1.0F, std::abs(d) / 14.0F), 0.7F) * (1.0F + 0.5F * both);
    if (broad < 0.7F) {
      const std::array<Spot, 2> line{{a, b}};
      on.line(line, {0.8F + 0.2F * both, 1.5F + both});
      continue;
    }
    // The line now, and behind it where it has just been.
    for (int ago = 3; ago >= 0; --ago) {
      const float swing = broad * std::cos(phase_[n] - 0.5F * static_cast<float>(ago));
      line_.clear();
      for (int i = 0; i <= 60; ++i) {
        const float u = static_cast<float>(i) / 60.0F;
        const float s = swing * std::sin(5.0F * kPi * u) * std::pow(std::max(0.0F, std::sin(kPi * u)), 0.35F);
        line_.push_back({a.x + (b.x - a.x) * u + across.x * s, a.y + (b.y - a.y) * u + across.y * s});
      }
      on.line(line_, ago > 0 ? Stroke{0.42F - 0.09F * static_cast<float>(ago), 0.9F}
                             : Stroke{0.72F + 0.28F * both, 1.3F + 0.6F * both});
    }
  }
  for (std::size_t n = 0; n < 12; ++n) {
    const bool pointed = static_cast<int>(n) == scene.note, sounds = loud[n] > 0.12F;
    const float size = 5.0F + 2.5F * loud[n] + (pointed ? 2.0F : 0.0F);
    on.disc(notes_[n], size, sounds ? 1.0F : 0.0F);
    on.circle(notes_[n], size, {1.0F, 1.4F});
    // As far out as its letters need in that direction, so that all are equally near to the circle.
    const float turn = static_cast<float>(n) / 12.0F;
    const juce::String text = utf8(kNames[n]);
    const Spot out{std::abs(std::sin(kTurn * turn)), std::abs(std::cos(kTurn * turn))};
    const Spot name = there(turn, outer + 8.0F + out.x * (text.length() > 1 ? 10.0F : 6.0F) + out.y * 6.0F);
    words.push_back({text,
                     {name.x, name.y + 6.0F},
                     sounds || pointed ? 1.0F : 0.62F,
                     true,
                     juce::Justification::horizontallyCentred});
  }
}

/// The first one within 18 points.
int TuningFigure::note_at(Spot p) const {
  for (std::size_t n = 0; n < notes_.size(); ++n)
    if (std::hypot(notes_[n].x - p.x, notes_[n].y - p.y) < 18.0F) return static_cast<int>(n);
  return -1;
}
/// The angle from the top, clockwise: once around is an octave.
float TuningFigure::cents_at(Spot p) const {
  const float turn = (std::atan2(p.y - middle_.y, p.x - middle_.x) + 0.5F * kPi) / kTurn;
  return 1200.0F * (turn - std::floor(turn));
}

}  // namespace bdsm::plugin::piano
