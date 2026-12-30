// -- Plugin / PianoFigure: camera, ring, board, case and microphones ----------------------------------------
// OBJECT:    PianoFigure (piano_figure.hpp).
// INVARIANT: that header's.
// ENFORCED:  test: as piano_figure.hpp says.
// SEE:       piano_figure.hpp (what is drawn over what).

#include "piano_figure.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <numbers>

#include "pattern.hpp"

namespace bdsm::plugin::piano {

namespace {

constexpr float kPi = std::numbers::pi_v<float>;
constexpr float kTurn = 2.0F * kPi;
constexpr float kFoot = -0.17F, kRimTop = 0.13F;  ///< the case's lower and upper edge [m], from the board
constexpr float kLidOpen = 38.0F * kPi / 180.0F;  ///< how far the lid is open [rad]
constexpr float kGlide = 8.4F;                    ///< how fast the camera gets where it should be [1/s]
constexpr float kKey = 0.0235F;                   ///< a white key's width [m]
constexpr float kSoft = 0.45F;                    ///< how bright the ring is through the piano
constexpr float kSoftWide = 3.6F;                 ///< and how soft [pt]

/// An index as C++'s arrays want it.
constexpr std::size_t at_(int i) { return static_cast<std::size_t>(i); }
/// The angle between -pi and pi.
float turned(float a) { return a - kTurn * std::floor((a + kPi) / kTurn); }
/// Which of the ring's signs is in front when it is turned so far.
int in_front(float ring) {
  const int i = juce::roundToInt(ring) % kMaterials;
  return i < 0 ? i + kMaterials : i;
}
/// How large a sign on the ground is, with so many points to the meter there [pt].
float sign_size(float points, float least = 16.0F) { return std::clamp(0.135F * points, least, 46.0F); }
/// The disc under the chosen one: how large it is at least, and its radius as a part of the sign [pt].
constexpr float kChosen = 18.0F, kDisc = 0.74F;
/// The ring's inner radius, and how broad it is: the piano reaches over both [m].
float ring_radius(const GrandShape& piano) { return 0.43F * piano.long_m; }
/// And how broad it is [m].
float ring_broad(const GrandShape& piano) { return 0.13F * piano.long_m; }
/// And how far from the middle its signs lie [m].
float ring_signs(const GrandShape& piano) { return ring_radius(piano) + 0.53F * ring_broad(piano); }
/// Whether key k is a black one.
bool black(int k) {
  constexpr std::array<bool, 12> kBlack{false, true,  false, false, true,  false,
                                        true,  false, false, true,  false, true};  // from the A on
  return kBlack[at_(k % 12)];
}

}  // namespace

// ===========================================================================================================
// The camera
// ===========================================================================================================

/// The way from the eye to the point, measured along the camera's three axes; what lies twice as far away is
/// drawn half as large.
Spot PianoFigure::spot(Point p, float* far) const {
  const auto& [eye, f, r, u] = camera_;
  const float a = p.x - piano_->middle.x - eye[0], b = piano_->middle.y - p.y - eye[1], c = p.z - eye[2];
  const float d = a * f[0] + b * f[1] + c * f[2];
  if (far != nullptr) *far = d;
  return {origin_.x + scale_ * (a * r[0] + b * r[1]) / d,
          origin_.y - scale_ * (a * u[0] + b * u[1] + c * u[2]) / d};
}

/// The other way round than spot(): the line of sight through `p`, followed until it is at that height. One
/// that is level, or that has it behind it, never gets there.
std::optional<Place> PianoFigure::at(Spot p, float height) const {
  if (piano_ == nullptr) return {};
  const auto& [eye, f, r, u] = camera_;
  const float a = (p.x - origin_.x) / scale_, b = (origin_.y - p.y) / scale_;
  const float dx = f[0] + r[0] * a + u[0] * b, dy = f[1] + r[1] * a + u[1] * b, dz = f[2] + u[2] * b;
  const float s = (height - eye[2]) / dz;
  if (!(s > 0.0F) || !std::isfinite(s)) return {};
  return Place{eye[0] + s * dx + piano_->middle.x, piano_->middle.y - eye[1] - s * dy};
}

/// y runs to the player's right and an angle to the left, hence the minus.
Place PianoFigure::around(float r, float turn) const {
  return {piano_->middle.x + r * std::cos(turn), piano_->middle.y - r * std::sin(turn)};
}

/// Never quite level, where the board would be a line, nor quite from above, where nothing says which way is
/// up.
void PianoFigure::look_at_once(Look look) noexcept {
  look_ = {look.turn, std::clamp(look.tilt, 0.06F, 1.53F)};
  to_.reset();
}

/// Everything that has to be seen is put into a picture of the scale 1; its extent there says how large the
/// scale can be. While there is something to see the camera sways a little, so that one sees that the piano
/// is a body.
void PianoFigure::move_camera(const Canvas& on, const Scene& scene) {
  const float w = static_cast<float>(on.width()) / on.scale(),
              h = static_cast<float>(on.height()) / on.scale();
  const float glide = 1.0F - std::exp(-kGlide * scene.step_s);
  if (to_) {
    const float turn = turned(to_->turn - look_.turn), tilt = to_->tilt - look_.tilt;
    look_.turn += glide * turn, look_.tilt += glide * tilt;
    if (std::abs(turn) + std::abs(tilt) < 0.002F) to_.reset();
  }
  if (scene.strings->moves()) sway_s_ += scene.step_s;
  const float turn = look_.turn + 0.085F * std::sin(0.22F * sway_s_);

  std::vector<Point> seen;
  for (const Place& p : piano_->rim) seen.push_back({p.x, p.y, kRimTop}), seen.push_back({p.x, p.y, kFoot});
  for (const Place& p : piano_->lid)
    seen.push_back({p.x, p.y * std::cos(kLidOpen), kRimTop + p.y * std::sin(kLidOpen)});
  if (with_mics_) {
    for (const engine::MicStand& m : scene.mics.rig.stand) {
      const auto x = static_cast<float>(m.at.place.x), y = static_cast<float>(m.at.place.y);
      seen.push_back({x, y, static_cast<float>(m.at.place.z) + 0.06F}), seen.push_back({x, y, kFloor});
    }
  } else {
    const float reach = ring_radius(*piano_) + ring_broad(*piano_) + 0.03F;
    for (int i = 0; i < 48; ++i) {
      const Place p = around(reach, static_cast<float>(i) / 48.0F * kTurn);
      seen.push_back({p.x, p.y, kFloor});
    }
  }
  float broad = 0.0F;
  for (const Point& p : seen)
    broad = std::max(broad, std::hypot(p.x - piano_->middle.x, p.y - piano_->middle.y));
  const bool first = far_ == 0.0F;
  const float far = std::max(4.9F, 2.1F * broad), step = first ? 1.0F : held_ ? 0.0F : glide;
  far_ += (far - far_) * step;

  const float ct = std::cos(look_.tilt), st = std::sin(look_.tilt);
  camera_.eye = {far_ * ct * std::cos(turn), far_ * ct * std::sin(turn), far_ * st};
  for (std::size_t i = 0; i < 3; ++i) camera_.forward[i] = -camera_.eye[i] / far_;
  const auto& f = camera_.forward;
  const float n = std::max(1e-6F, std::hypot(f[0], f[1]));
  camera_.right = {f[1] / n, -f[0] / n, 0.0F};
  const auto& r = camera_.right;
  camera_.up = {r[1] * f[2], -r[0] * f[2], r[0] * f[1] - r[1] * f[0]};

  const float was = scale_;
  const Spot there = origin_;
  scale_ = 1.0F, origin_ = {};
  float x0 = 1e9F, x1 = -1e9F, y0 = 1e9F, y1 = -1e9F;
  for (const Point& p : seen) {
    const Spot s = spot(p);
    x0 = std::min(x0, s.x), x1 = std::max(x1, s.x), y0 = std::min(y0, s.y), y1 = std::max(y1, s.y);
  }
  const float margin = with_mics_ ? 80.0F : 16.0F;
  float scale = std::min((w - margin) / (x1 - x0), (h - 20.0F) / (y1 - y0)), low = scale * y1;
  if (!with_mics_) {
    // From low down the ring is so flat that the disc of the chosen sign, which doesn't get flat, reaches
    // below it.
    const Place p = around(ring_signs(*piano_), turn);
    float deep = 1.0F;
    const float y = spot({p.x, p.y, kFloor}, &deep).y;
    for (int again = 0; again < 3; ++again) {
      low = std::max(scale * y1, scale * y + kDisc * sign_size(scale / deep, kChosen));
      scale *= std::min(1.0F, (h - 20.0F) / (low - scale * y0));
    }
  }
  const Spot middle{0.5F * w - 0.5F * scale * (x0 + x1), 0.5F * h - 0.5F * (scale * y0 + low)};
  scale_ = was + (scale - was) * step;
  origin_ = {there.x + (middle.x - there.x) * step, there.y + (middle.y - there.y) * step};
}

// ===========================================================================================================
// The ring
// ===========================================================================================================

/// Of 120 pieces. A circle in space is an ellipse in the picture, though its middle is not the circle's.
void PianoFigure::hoop(Canvas& on, float r, float tone, bool soft) {
  line_.clear();
  for (int i = 0; i < 120; ++i) {
    const Place p = around(r, static_cast<float>(i) / 120.0F * kTurn);
    line_.push_back(spot({p.x, p.y, kFloor}));
  }
  soft ? on.glow(line_, kSoft * tone, kSoftWide, true) : on.line(line_, {tone, 1.0F}, true);
}

/// Four circles, twelve fields with their signs, and the keys' points from the lowest to the highest round
/// the back. The signs of materials that no board has been computed for are faint.
void PianoFigure::draw_ring(Canvas& on, const Scene& scene, bool soft) {
  const float r = ring_radius(*piano_), broad = ring_broad(*piano_);
  hoop(on, r - 0.035F, 0.24F, soft), hoop(on, r, 0.55F, soft);
  hoop(on, r + broad, 0.55F, soft), hoop(on, r + broad + 0.025F, 0.24F, soft);
  const auto draw = [&](std::span<const Spot> line, float tone) {
    soft ? on.glow(line, kSoft * tone, kSoftWide) : on.line(line, {tone, 1.0F});
  };
  for (int k = 0; k < kKeys; ++k) {
    const Place p = around(r - 0.035F, ring_turn_ - kPi - (static_cast<float>(k) - 43.5F) / 87.0F * 2.35F);
    const float high = std::pow(std::min(1.0F, 1.1F * scene.strings->loud(k)), 0.55F);
    const std::array<Spot, 2> stem{{spot({p.x, p.y, kFloor}), spot({p.x, p.y, kFloor + 0.42F * high})}};
    if (high > 0.05F) draw(stem, 0.3F + 0.5F * high);
    if (!soft) on.disc(stem[1], 1.1F + 1.5F * high, 0.5F + 0.5F * high);
  }
  for (int i = 0; i < kMaterials; ++i) {
    const float turn = ring_turn_ + (static_cast<float>(i) + 0.5F - ring_) / kMaterials * kTurn;
    const Place a = around(r, turn), b = around(r + broad, turn);
    const std::array<Spot, 2> line{{spot({a.x, a.y, kFloor}), spot({b.x, b.y, kFloor})}};
    draw(line, 0.34F);
  }
  for (int i = 0; i < kMaterials; ++i) {
    const float turn = ring_turn_ + (static_cast<float>(i) - ring_) / kMaterials * kTurn;
    const Place p = around(ring_signs(*piano_), turn);
    float far = 1.0F;
    const Spot s = spot({p.x, p.y, kFloor}, &far);
    const float size = sign_size(scale_ / far);
    sign_at_[at_(i)] = s, sign_size_[at_(i)] = size;
    const float tone = i == scene.material ? 1.0F : i == kSpruce ? 0.8F : 0.46F;
    soft ? glow_sign(on, sign_of(i), s, size, kSoft * tone, kSoftWide)
         : draw_sign(on, sign_of(i), s, size, {tone, 1.35F});
  }
}

/// The other signs pass over the disc while the ring turns.
void PianoFigure::draw_chosen(Canvas& on, const Scene& scene) {
  juce::ignoreUnused(scene);
  const float r = ring_signs(*piano_);
  const Place p = around(r, ring_turn_);
  float far = 1.0F;
  const Spot s = spot({p.x, p.y, kFloor}, &far);
  const float size = sign_size(scale_ / far, kChosen);
  on.disc(s, kDisc * size, 1.0F);
  const int front = in_front(ring_);
  const float away = ring_ - std::round(ring_);
  for (const int next : {0, away > 0.0F ? 1 : -1}) {
    const Place there = around(r, ring_turn_ + (static_cast<float>(next) - away) / kMaterials * kTurn);
    draw_sign(on, sign_of((front + next + kMaterials) % kMaterials), spot({there.x, there.y, kFloor}), size,
              {0.0F, 1.6F}, s, 0.72F * size);
  }
}

/// A little beyond its two edges as well. Without the ring in the picture there is nothing to take.
std::optional<float> PianoFigure::on_ring(Spot p) const {
  const std::optional<Place> there = at(p, kFloor);
  if (with_mics_ || !there) return {};
  const float x = there->x - piano_->middle.x, y = piano_->middle.y - there->y, r = std::hypot(x, y);
  const float inner = ring_radius(*piano_);
  if (r < inner - 0.02F || r > inner + ring_broad(*piano_) + 0.05F) return {};
  return std::atan2(y, x);
}

/// A circle around each sign, never smaller than a finger.
int PianoFigure::material_at(Spot p) const {
  if (with_mics_ || piano_ == nullptr) return -1;
  for (int i = 0; i < kMaterials; ++i) {
    const Spot s = sign_at_[at_(i)];
    if (std::hypot(s.x - p.x, s.y - p.y) < std::max(22.0F, 0.75F * sign_size_[at_(i)])) return i;
  }
  return -1;
}

/// Three circles, a meter apart, and twelve lines out from the first to the last.
void PianoFigure::draw_meters(Canvas& on, bool soft) {
  for (const float r : {1.0F, 2.0F, 3.0F}) hoop(on, r, 0.3F, soft);
  for (int i = 0; i < 12; ++i) {
    const float turn = static_cast<float>(i) / 12.0F * kTurn;
    const Place a = around(1.0F, turn), b = around(3.0F, turn);
    const std::array<Spot, 2> line{{spot({a.x, a.y, kFloor}), spot({b.x, b.y, kFloor})}};
    soft ? on.glow(line, kSoft * 0.16F, kSoftWide) : on.line(line, {0.16F, 1.0F});
  }
}

/// At the first place on each circle, from the front on, that lies well within the picture and not behind the
/// piano.
void PianoFigure::name_meters(Canvas& on, std::vector<Word>& words) {
  const float w = static_cast<float>(on.width()) / on.scale(),
              h = static_cast<float>(on.height()) / on.scale();
  for (const int r : {1, 2, 3})
    for (const float beside : {0.5F, -0.5F, 0.9F, -0.9F, 0.1F, 1.4F, -1.4F}) {
      const Place p = around(static_cast<float>(r), look_.turn + beside);
      const Spot s = spot({p.x, p.y, kFloor});
      if (s.x < 30.0F || s.x > w - 30.0F || s.y < 20.0F || s.y > h - 14.0F) continue;
      const auto column = std::min(at_(static_cast<int>(s.x * on.scale())), at_(on.width() - 1));
      if (outline_.row(static_cast<int>(s.y * on.scale()))[column] > 0) continue;
      say(on, words,
          {juce::String(r) + " m",
           {s.x, s.y + 4.0F},
           0.62F,
           false,
           juce::Justification::horizontallyCentred});
      break;
    }
}

// ===========================================================================================================
// The board and the keys
// ===========================================================================================================

/// Where a point of a line lies on the plate never changes, so it is looked up once for each piano, and a
/// picture only asks how high the plate is there.
void PianoFigure::lay_tracks(const Scene& scene) {
  if (piano_ == scene.piano && !along_.empty()) return;
  piano_ = scene.piano;
  const auto lay = [&](const std::vector<GrandShape::Ripple>& lines, bool along) {
    std::vector<Track> tracks;
    for (const GrandShape::Ripple& l : lines) {
      Track track;
      for (int i = 0; i < kAlong; ++i) {
        const float w = l.from + (l.to - l.from) * static_cast<float>(i) / static_cast<float>(kAlong - 1);
        track.place.push_back(along ? Place{w, l.at} : Place{l.at, w});
        track.corner.push_back(scene.board->corner_of(track.place.back()));
      }
      tracks.push_back(std::move(track));
    }
    return tracks;
  };
  along_ = lay(piano_->along, true), across_ = lay(piano_->across, false);
}

/// The set that lies more across the look, from its nearest line on. The farther a line has moved, the
/// brighter it is there: by the mean of a few points around, so that it nowhere changes at once.
void PianoFigure::draw_board(Canvas& on, const Scene& scene) {
  const bool along = 1.05F * std::abs(camera_.eye[1]) >= std::abs(camera_.eye[0]);
  const std::vector<Track>& tracks = along ? along_ : across_;
  // The lines of a set begin at the bass side, or at the hammers.
  const bool from_last = along ? camera_.eye[1] < 0.0F : camera_.eye[0] > 0.0F;
  front_.begin(on.width(), on.scale());
  for (std::size_t i = 0; i < tracks.size(); ++i) {
    const Track& t = tracks[from_last ? tracks.size() - 1 - i : i];
    line_.clear(), high_.clear();
    for (std::size_t j = 0; j < t.place.size(); ++j) {
      const bool edge = j == 0 || j + 1 == t.place.size();
      const float z = edge ? 0.0F : scene.board->height(t.corner[j]);
      high_.push_back(z), line_.push_back(spot({t.place[j].x, t.place[j].y, z}));
    }
    constexpr std::size_t kPiece = 3, kAround = 5;
    for (std::size_t j = 0; j + 1 < line_.size(); j += kPiece) {
      const std::size_t n = std::min(kPiece + 1, line_.size() - j);
      const std::size_t from = j > kAround ? j - kAround : 0, to = std::min(j + n + kAround, high_.size());
      float moved = 0.0F;
      for (std::size_t g = from; g < to; ++g) moved += std::abs(high_[g]);
      moved /= static_cast<float>(to - from);
      const Stroke how{0.3F + 0.7F * std::pow(std::min(1.0F, moved / 0.027F), 0.55F),
                       0.9F + 0.4F * std::min(1.0F, moved / 0.04F)};
      on.line(std::span<const Spot>(line_).subspan(j, n), how, false, &front_);
    }
    front_.raise(line_, 0.0F);
  }
}

/// In front of the board, at the height of the hands.
void PianoFigure::draw_keys(Canvas& on, const Scene& scene) {
  constexpr float kHigh = 0.05F;
  const float y0 = 0.5F * piano_->broad - 26.0F * kKey;
  const float front = piano_->front + 0.02F, back = piano_->front + 0.17F;
  const auto key = [&](float from, float a, float b) {
    side_ = {spot({from, a, kHigh}), spot({back, a, kHigh}), spot({back, b, kHigh}), spot({from, b, kHigh})};
  };
  int white = 0;
  for (int k = 0; k < kKeys; ++k) {
    const float lit = std::max(scene.held[at_(k)] ? 0.95F : 0.0F, scene.strings->flash(k));
    const float a = y0 + (static_cast<float>(white) - (black(k) ? 0.3F : 0.0F)) * kKey;
    key(black(k) ? front + 0.05F : front, a, a + (black(k) ? 0.6F : 1.0F) * kKey);
    if (lit > 0.04F) on.shape(side_), on.fill(lit);
    if (!black(k)) ++white;
  }
  for (int i = 0; i <= 52; ++i) {
    const float y = y0 + static_cast<float>(i) * kKey;
    const std::array<Spot, 2> line{{spot({front, y, kHigh}), spot({back, y, kHigh})}};
    on.line(line, {0.42F, 1.0F});
  }
  const std::array<Spot, 2> edge{{spot({front, y0, kHigh}), spot({front, y0 + 52.0F * kKey, kHigh})}};
  on.line(edge, {0.42F, 1.0F});
}

// ===========================================================================================================
// The case
// ===========================================================================================================

/// By which side of its line the camera is on, seen from above.
void PianoFigure::find_sides() {
  const std::vector<Place>& rim = piano_->rim;
  const float x = camera_.eye[0] + piano_->middle.x, y = piano_->middle.y - camera_.eye[1];
  faces_us_.assign(rim.size(), false);
  for (std::size_t i = 0; i < rim.size(); ++i) {
    const Place p = rim[i], q = rim[(i + 1) % rim.size()];
    faces_us_[i] = (x - p.x) * (q.y - p.y) - (y - p.y) * (q.x - p.x) > 0.0F;
  }
}

/// The two edges, and the sides between them: together that is all that the case covers.
void PianoFigure::add_outline(Canvas& on) {
  const std::vector<Place>& rim = piano_->rim;
  for (const float z : {kFoot, kRimTop}) {
    line_.clear();
    for (const Place& p : rim) line_.push_back(spot({p.x, p.y, z}));
    on.shape(line_);
  }
  for (std::size_t i = 0; i < rim.size(); ++i) {
    if (!faces_us_[i]) continue;
    const Place p = rim[i], q = rim[(i + 1) % rim.size()];
    side_ = {spot({p.x, p.y, kRimTop}), spot({q.x, q.y, kRimTop}), spot({q.x, q.y, kFoot}),
             spot({p.x, p.y, kFoot})};
    on.shape(side_);
  }
}

/// A side has an upright line where the next one looks away, and at the corners.
void PianoFigure::draw_case(Canvas& on) {
  const std::vector<Place>& rim = piano_->rim;
  const std::size_t n = rim.size();
  for (std::size_t i = 0; i < n; ++i) {
    if (!faces_us_[i]) continue;
    const Place p = rim[i], q = rim[(i + 1) % n];
    side_ = {spot({p.x, p.y, kRimTop}), spot({q.x, q.y, kRimTop}), spot({q.x, q.y, kFoot}),
             spot({p.x, p.y, kFoot})};
    on.shape(side_);
  }
  on.fill(0.0F);
  const auto sharp = [&](std::size_t i) {
    const Place a = rim[(i + n - 1) % n], p = rim[i], b = rim[(i + 1) % n];
    return std::abs(turned(std::atan2(b.y - p.y, b.x - p.x) - std::atan2(p.y - a.y, p.x - a.x))) > 0.9F;
  };
  constexpr Stroke kEdge{0.5F, 1.0F};
  for (std::size_t i = 0; i < n; ++i) {
    const Place p = rim[i], q = rim[(i + 1) % n];
    if (faces_us_[i]) {
      const std::array<Spot, 2> foot{{spot({p.x, p.y, kFoot}), spot({q.x, q.y, kFoot})}};
      on.line(foot, kEdge);
    }
    if (faces_us_[(i + n - 1) % n] != faces_us_[i] || (faces_us_[i] && sharp(i))) {
      const std::array<Spot, 2> upright{{spot({p.x, p.y, kRimTop}), spot({p.x, p.y, kFoot})}};
      on.line(upright, kEdge);
    }
  }
}

// ===========================================================================================================
// The microphones
// ===========================================================================================================

/// Each on a line down to what is below it, the board, the case or the ground. Around it a circle that grows
/// with what it hears of the strings now, by its distance to them and the way it points. The chosen one has
/// its pattern, in the plane through its axis that lies most across the look. Where one is still being moved
/// to its new place in the sound, a small ring stands at the old one.
void PianoFigure::draw_mics(Canvas& on, const Scene& scene, std::vector<Word>& words) {
  const auto& f = camera_.forward;
  for (int m = 0; m < engine::MicRig::kMics; ++m) {
    const engine::MicStand& stand = scene.mics.stand(m);
    const Point p{static_cast<float>(stand.at.place.x), static_cast<float>(stand.at.place.y),
                  static_cast<float>(stand.at.place.z)};
    const output::Vec3 aim = stand.at.aim;
    const double length = std::max(1e-9, std::sqrt(aim.x * aim.x + aim.y * aim.y + aim.z * aim.z));
    const Point a{static_cast<float>(aim.x / length), static_cast<float>(aim.y / length),
                  static_cast<float>(aim.z / length)};
    const auto pressure = static_cast<float>(pressure_of(stand.at));
    const bool chosen = m == scene.mic, sounds = stand.on && scene.mics_play;
    const Place below{p.x, p.y};
    float ground = kFloor;
    if (lies_within(piano_->edge, below))
      ground = scene.board->height(scene.board->corner_of(below));
    else if (lies_within(piano_->rim, below))
      ground = 0.0F;

    if (chosen) {
      // Across the axis and across the look; the frame of the camera has y the other way round.
      const Point look{f[0], -f[1], f[2]};
      Point side{a.y * look.z - a.z * look.y, a.z * look.x - a.x * look.z, a.x * look.y - a.y * look.x};
      float n = std::sqrt(side.x * side.x + side.y * side.y + side.z * side.z);
      if (n < 0.05F) side = {camera_.right[0], -camera_.right[1], 0.0F}, n = 1.0F;
      line_.clear();
      for (int i = 0; i < 72; ++i) {
        const float t = static_cast<float>(i) / 72.0F * kTurn, c = std::cos(t), s = std::sin(t) / n;
        const float r = 0.34F * std::abs(pressure + (1.0F - pressure) * c);
        line_.push_back(spot({p.x + r * (c * a.x + s * side.x), p.y + r * (c * a.y + s * side.y),
                              p.z + r * (c * a.z + s * side.z)}));
      }
      on.line(line_, {0.62F, 1.0F}, true);
    }
    line_.clear();
    for (int i = 0; i < 24; ++i) {
      const float t = static_cast<float>(i) / 24.0F * kTurn;
      line_.push_back(spot({p.x + 0.035F * std::cos(t), p.y + 0.035F * std::sin(t), ground}));
    }
    on.line(line_, {0.55F, 1.0F}, true);

    float far = 1.0F;
    const Spot s = spot(p, &far), foot = spot({p.x, p.y, ground});
    mic_at_[at_(m)] = s;
    if (chosen) {
      const std::array<Spot, 2> stem{{s, foot}};
      on.line(stem, {0.9F, 1.0F});
    } else {
      const float long_pt = std::hypot(foot.x - s.x, foot.y - s.y);
      for (float d = 0.0F; d < long_pt; d += 5.0F) {
        const float t0 = d / long_pt, t1 = std::min(1.0F, (d + 2.0F) / long_pt);
        const std::array<Spot, 2> dash{{{s.x + (foot.x - s.x) * t0, s.y + (foot.y - s.y) * t0},
                                        {s.x + (foot.x - s.x) * t1, s.y + (foot.y - s.y) * t1}}};
        on.line(dash, {0.5F, 1.0F});
      }
    }

    float level = 0.0F;
    if (sounds)
      for (int k = 0; k < kKeys; ++k) {
        const float loud = scene.strings->loud(k);
        if (loud < StringMotion::kSounds) continue;
        const Place end = piano_->strings[at_(k)].bridge;
        const float x = end.x - p.x, y = end.y - p.y, z = -p.z, d = std::sqrt(x * x + y * y + z * z);
        const float much = pressure + (1.0F - pressure) * (x * a.x + y * a.y + z * a.z) / std::max(0.01F, d);
        level += std::pow(loud * much * 0.6F / std::max(0.12F, d), 2.0F);
      }
    level = std::sqrt(level);
    const float size = std::clamp(0.034F * scale_ / far, 6.0F, 11.0F);
    if (level > 0.01F)
      on.circle(s, size + 3.0F + 24.0F * std::min(1.5F, level), {0.2F + 0.5F * std::min(1.0F, level), 1.0F});
    if (const std::optional<output::Vec3>& old = scene.heard[at_(m)]; sounds && old) {
      const Spot o =
          spot({static_cast<float>(old->x), static_cast<float>(old->y), static_cast<float>(old->z)});
      if (std::hypot(o.x - s.x, o.y - s.y) > 3.0F) on.circle(o, 4.0F, {0.6F, 1.0F});
    }
    if (m < 2) {  // the first pair round, the second one square
      on.disc(s, size, sounds ? 1.0F : 0.0F);
      on.circle(s, size, {chosen || sounds ? 1.0F : 0.6F, 1.2F});
    } else {
      const float b = 0.9F * size;
      const std::array<Spot, 4> box{
          {{s.x - b, s.y - b}, {s.x + b, s.y - b}, {s.x + b, s.y + b}, {s.x - b, s.y + b}}};
      on.shape(box);
      on.fill(sounds ? 1.0F : 0.0F);
      on.line(box, {chosen || sounds ? 1.0F : 0.6F, 1.2F}, true);
    }
    say(on, words, {kMicSigns[at_(m)], {s.x + size + 7.0F, s.y + 4.0F}, chosen ? 1.0F : 0.75F});
  }
}

/// The nearest within 26 points.
int PianoFigure::mic_at(Spot p) const {
  if (!with_mics_ || piano_ == nullptr) return -1;
  int best = -1;
  float least = 26.0F;
  for (int m = 0; m < engine::MicRig::kMics; ++m) {
    const Spot s = mic_at_[at_(m)];
    if (const float far = std::hypot(s.x - p.x, s.y - p.y); far < least) least = far, best = m;
  }
  return best;
}

// ===========================================================================================================
// All of it
// ===========================================================================================================

/// From the back to the front: the sharp ring without what the piano covers, the lid, the board, the keys,
/// the case, over all these the soft ring, and on top the rim and the microphones or the chosen sign.
void PianoFigure::draw(Canvas& on, const Scene& scene, std::vector<Word>& words) {
  lay_tracks(scene);
  move_camera(on, scene);
  const float glide = 1.0F - std::exp(-kGlide * scene.step_s);
  if (!ring_held_) {  // back to spruce, by the shorter way
    ring_ -= static_cast<float>(kMaterials) * std::round(ring_ / static_cast<float>(kMaterials));
    ring_ -= ring_ * glide;
  }
  ring_turn_ += turned(look_.turn - ring_turn_) * 0.5F * glide;

  const float w = static_cast<float>(on.width()) / on.scale(),
              h = static_cast<float>(on.height()) / on.scale();
  find_sides();
  outline_.begin(w, h, on.scale());
  add_outline(outline_);
  outline_.fill(1.0F);
  soft_.begin(w, h, 0.5F * on.scale());
  for (const bool soft : {false, true})
    with_mics_ ? draw_meters(soft ? soft_ : on, soft) : draw_ring(soft ? soft_ : on, scene, soft);
  on.cut(outline_);
  if (with_mics_) name_meters(on, words);

  // The lid: its edge, and the stick that holds it.
  const float c = std::cos(kLidOpen), s = std::sin(kLidOpen);
  line_.clear();
  for (const Place& p : piano_->lid) line_.push_back(spot({p.x, p.y * c, kRimTop + p.y * s}));
  on.line(line_, {0.5F, 1.0F}, true);
  const float x = 0.13F * piano_->long_m / 2.11F, y = piano_->broad;
  const std::array<Spot, 2> stick{{spot({x, y, kRimTop}), spot({x, y * c, kRimTop + y * s})}};
  on.line(stick, {0.5F, 1.0F});
  // Of both only what stands out over the rim: nothing crosses the board's lines, and from above no end of
  // the stick is left lying beside them.
  line_.clear();
  for (const Place& p : piano_->rim) line_.push_back(spot({p.x, p.y, kRimTop}));
  on.shape(line_), on.fill(0.0F);

  draw_board(on, scene);
  draw_keys(on, scene);
  draw_case(on);
  on.add(soft_, outline_);
  line_.clear();
  for (const Place& p : piano_->rim) line_.push_back(spot({p.x, p.y, kRimTop}));
  on.line(line_, {1.0F, 1.6F}, true);
  if (with_mics_) {
    draw_mics(on, scene, words);
    return;
  }
  draw_chosen(on, scene);
  if (scene.material >= 0) {
    const Spot m = sign_at_[at_(scene.material)];
    say(on, words,
        {kMaterialNames[at_(scene.material)],
         {m.x, m.y - std::max(22.0F, 0.75F * sign_size_[at_(scene.material)]) - 6.0F},
         1.0F,
         false,
         juce::Justification::horizontallyCentred});
  }
}

}  // namespace bdsm::plugin::piano
