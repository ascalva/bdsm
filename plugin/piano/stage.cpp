// -- Plugin / Stage: pictures and hands ---------------------------------------------------------------------
// OBJECT:    Stage (stage.hpp).
// INVARIANT: that header's.
// ENFORCED:  test: as stage.hpp says.
// SEE:       stage.hpp (what a hand does where).

#include "stage.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <utility>

#include "look.hpp"

namespace bdsm::plugin::piano {

namespace {

constexpr float kTouch = 0.62F;   ///< how hard a hand plays a string,
constexpr float kStroke = 0.70F;  ///< and a hammer
constexpr float kPoke = 0.11F;    ///< how far a finger pushes the board of the picture [m],
constexpr float kRub = 0.03F;     ///< and how far in each step on its way over it
constexpr float kLatest = 0.1F;   ///< a picture that comes late moves on by no more than this [s]
constexpr float kMeant = 3.0F;    ///< a hand that has gone so far wants to move a note, and not to click [pt]

/// A pointer's place.
Spot place_of(const juce::MouseEvent& e) { return {e.position.x, e.position.y}; }

}  // namespace

/// The picture covers all of it, so nothing behind it has to be drawn.
Stage::Stage(PianoModel model, Hands hands) : hands_(std::move(hands)) {
  setOpaque(true);
  setTitle("The figure");
  use(model);
}

/// The figures notice by the scene's piano that it is another one.
void Stage::use(PianoModel model) {
  scene_.piano = &shape_of(model);
  board_ = std::make_unique<Plate>(*scene_.piano);
  strings_.rest();
  scene_.strings = &strings_, scene_.board = board_.get();
  wake();
}

/// Whatever a hand had on the last figure it lets go of, and what the pointer was over is no more. A note
/// that was on its way goes back: nobody has been told of it.
void Stage::show(Part part) {
  if (part == part_) return;
  drop();
  if (grip_ == Grip::note) scene_.cents[static_cast<std::size_t>(scene_.note)] = note_was_;
  part_ = part, grip_ = Grip::none;
  piano_.show_mics(part == Part::mics), piano_.hold(false), piano_.let_ring_go();
  scene_.over = scene_.note = scene_.material = -1;
  wake();
}

/// The camera glides there, which takes some pictures.
void Stage::look_from(PianoFigure::Look look) {
  piano_.look_from(look);
  wake();
}

/// The soundboard and the microphones are two views of one figure.
Figure& Stage::figure() noexcept {
  switch (part_) {
    case Part::strings:
      return tower_;
    case Part::hammers:
      return sun_;
    case Part::dampers:
      return moon_;
    case Part::tuning:
      return star_;
    case Part::board:
    case Part::mics:
      break;
  }
  return piano_;
}

// ===========================================================================================================
// Pictures
// ===========================================================================================================

/// The board moves only where it is seen. What a picture moves on by is the time since the last one, and not
/// since the last step: some hosts draw less often than they are asked to.
void Stage::step(float dt_s) {
  strings_.step(dt_s);
  if (part_ == Part::board || part_ == Part::mics)
    board_->step(strings_, dt_s);
  else if (board_->moves())
    board_->rest();
  if (strings_.moves() || board_->moves() || grip_ != Grip::none) wake();
  if (awake_s_ <= 0.0F) return;
  awake_s_ -= dt_s;
  scene_.time_s += dt_s, scene_.step_s = std::min(scene_.step_s + dt_s, kLatest);
  fresh_ = true;
  repaint();
}

/// The ink's numbers become grays through a table, as opaque pixels.
void Stage::draw(float scale) {
  canvas_.begin(static_cast<float>(getWidth()), static_cast<float>(getHeight()), scale);
  words_.clear();
  figure().draw(canvas_, scene_, words_);
  scene_.step_s = 0.0F;
  if (picture_.getWidth() != canvas_.width() || picture_.getHeight() != canvas_.height())
    picture_ = juce::Image(juce::Image::ARGB, canvas_.width(), canvas_.height(), false);
  std::array<juce::PixelARGB, 256> gray;
  for (std::size_t i = 0; i < gray.size(); ++i)
    gray[i] = tone_of(*this, static_cast<float>(i) / 255.0F).getPixelARGB();
  const juce::Image::BitmapData pixels(picture_, juce::Image::BitmapData::writeOnly);
  for (int y = 0; y < canvas_.height(); ++y) {
    auto* const to = reinterpret_cast<juce::PixelARGB*>(pixels.getLinePointer(y));
    const std::span<const std::uint8_t> ink = canvas_.row(y);
    for (std::size_t x = 0; x < ink.size(); ++x) to[x] = gray[ink[x]];
  }
  fresh_ = false;
}

/// As fine as the screen, but no finer than twice as many pixels as points: more nobody sees, and it costs.
void Stage::paint(juce::Graphics& g) {
  const double began = juce::Time::getMillisecondCounterHiRes();
  const auto screen = static_cast<float>(g.getInternalContext().getPhysicalPixelScaleFactor());
  const float scale = std::clamp(screen, 1.0F, 2.0F);
  if (fresh_ || canvas_.scale() != scale) draw(scale);
  g.setImageResamplingQuality(juce::Graphics::lowResamplingQuality);
  g.drawImageTransformed(picture_, juce::AffineTransform::scale(1.0F / scale));
  for (const Word& w : words_)
    w.note ? write_note(g, w.text, w.at.x, w.at.y, tone_of(*this, w.tone))
           : write(g, w.text, w.at.x, w.at.y, mono(), tone_of(*this, w.tone), w.where);
  picture_ms_ = juce::Time::getMillisecondCounterHiRes() - began;
}

// ===========================================================================================================
// Hands
// ===========================================================================================================

/// What is under the pointer lights up, and the pointer's shape says whether one can take it. The eye among
/// the hammers looks at the pointer, so there every step is a new picture.
void Stage::point_at(Spot p) {
  const int over = figure().key_at(p), note = part_ == Part::tuning ? star_.note_at(p) : -1;
  const int material = part_ == Part::board ? piano_.material_at(p) : -1;
  if (over != scene_.over || note != scene_.note || material != scene_.material || part_ == Part::hammers)
    wake();
  scene_.hand = p, scene_.over = over, scene_.note = note, scene_.material = material;
  const bool takes = note >= 0 || material >= 0 || (part_ == Part::mics && piano_.mic_at(p) >= 0);
  setMouseCursor(takes                    ? juce::MouseCursor::PointingHandCursor
                 : part_ == Part::dampers ? juce::MouseCursor::LeftRightResizeCursor
                                          : juce::MouseCursor::NormalCursor);
}

/// Pointing plays nothing.
void Stage::mouseMove(const juce::MouseEvent& e) { point_at(place_of(e)); }
/// Nothing is pointed at any more.
void Stage::mouseExit(const juce::MouseEvent&) {
  scene_.hand.reset(), scene_.over = scene_.note = scene_.material = -1;
  wake();
}

/// A hand that comes back over a string which it still holds doesn't strike it again.
void Stage::press(int key, float velocity) {
  if (key < 0 || std::find(down_.begin(), down_.end(), key) != down_.end()) return;
  down_.push_back(key);
  hands_.press(key, velocity);
}
/// All at once: a hand that has run over many strings lets go of all of them.
void Stage::drop() {
  for (const int key : down_) hands_.release(key);
  down_.clear();
}

/// What the hand takes hold of here it keeps until it lets go, wherever it goes. On the soundboard the board
/// comes before the ring, which it covers, and beside both one turns the piano.
void Stage::mouseDown(const juce::MouseEvent& e) {
  if (!e.mods.isLeftButtonDown()) return;
  const Spot p = place_of(e);
  point_at(p);
  from_ = taken_ = p, look_was_ = piano_.look();
  switch (part_) {
    case Part::strings:
      grip_ = Grip::string;
      press(scene_.over, kTouch);
      break;
    case Part::hammers:
      grip_ = Grip::hammer;
      press(scene_.over, kStroke);
      break;
    case Part::dampers:
      grip_ = Grip::pedal;
      hands_.pedal(moon_.pedal_at(p));
      break;
    case Part::board: {
      const std::optional<Place> on = piano_.at(p, 0.0F);
      const std::optional<float> ring = piano_.on_ring(p);
      if (on && lies_within(scene_.piano->edge, *on)) {
        grip_ = Grip::board;
        board_->touch(*on, kPoke);
      } else if (ring) {
        grip_ = Grip::ring, ring_angle_ = *ring, ring_way_ = piano_.ring();
      } else {
        grip_ = Grip::view;
      }
      break;
    }
    case Part::mics:
      if (const int mic = piano_.mic_at(p); mic >= 0) {
        grip_ = Grip::mic;
        piano_.hold(true);
        hands_.choose_mic(mic);
        mics_were_ = scene_.mics;
        hold_mic(p, e.mods.isShiftDown());
      } else {
        grip_ = Grip::view;
      }
      break;
    case Part::tuning:
      if (scene_.note >= 0) {
        grip_ = Grip::note, note_moves_ = false, note_hand_ = star_.cents_at(p);
        note_was_ = note_way_ = scene_.cents[static_cast<std::size_t>(scene_.note)];
      }
      break;
  }
}

/// Whoever slides over the strings passes some between two events: all of them sound, to the one that lies
/// nearest to the pointer, which is the one that is lit.
void Stage::mouseDrag(const juce::MouseEvent& e) {
  const Spot p = place_of(e);
  scene_.hand = p;
  switch (grip_) {
    case Grip::none:
      return;
    case Grip::string: {
      const float a = tower_.key_height(from_), b = tower_.key_height(p);
      const int low = std::max(0, juce::roundToInt(std::min(a, b)));
      const int high = std::min(kKeys - 1, juce::roundToInt(std::max(a, b)));
      const auto pass = [&](int k) {
        if (tower_.on_string(k, p)) press(k, kTouch);
      };
      if (b >= a)
        for (int k = low; k <= high; ++k) pass(k);
      else
        for (int k = high; k >= low; --k) pass(k);
      scene_.over = tower_.key_at(p);
      break;
    }
    case Grip::hammer: {
      const int key = sun_.key_at(p);
      if (key >= 0 && (down_.empty() || down_.front() != key)) {
        drop();
        press(key, kStroke);
      }
      scene_.over = key;
      break;
    }
    case Grip::pedal:
      hands_.pedal(moon_.pedal_at(p));
      break;
    case Grip::board:
      if (const std::optional<Place> on = piano_.at(p, 0.0F); on && lies_within(scene_.piano->edge, *on))
        board_->touch(*on, kRub);
      break;
    case Grip::ring:
      drag_ring(p);
      break;
    case Grip::view:
      piano_.look_at_once(
          {look_was_.turn - 0.0075F * (p.x - taken_.x), look_was_.tilt + 0.0065F * (p.y - taken_.y)});
      if (on_turned) on_turned();
      break;
    case Grip::mic:
      drag_mic(p, e.mods.isShiftDown());
      break;
    case Grip::note: {
      // A hand shakes a little even in a click.
      note_moves_ = note_moves_ || std::hypot(p.x - taken_.x, p.y - taken_.y) > kMeant;
      if (!note_moves_) break;
      // As far as the hand has gone, wherever on its disc it has the note; and by a quarter of a tone at most
      // from its place in equal steps.
      const float usual = 100.0F * static_cast<float>(scene_.note);
      const float off = std::remainder(note_was_ + star_.cents_at(p) - note_hand_ - usual, 1200.0F);
      note_way_ = usual + std::clamp(off, -50.0F, 50.0F);
      scene_.cents[static_cast<std::size_t>(scene_.note)] = note_way_;
      break;
    }
  }
  from_ = p;
  wake();
}

/// By the angle that the hand has gone round the piano.
void Stage::drag_ring(Spot p) {
  const std::optional<Place> on = piano_.at(p, PianoFigure::kFloor);
  if (!on) return;
  const float angle = std::atan2(scene_.piano->middle.y - on->y, on->x - scene_.piano->middle.x);
  constexpr float kTurn = 2.0F * std::numbers::pi_v<float>;
  ring_way_ -= std::remainder(angle - ring_angle_, kTurn) / kTurn * kMaterials;
  ring_angle_ = angle;
  piano_.turn_ring(ring_way_);
}

/// Two places belong together from here on: the hand's and the microphone's.
void Stage::hold_mic(Spot p, bool lifts) {
  mic_was_ = scene_.mics.stand(scene_.mic).at.place;
  mic_hand_ = p, lifts_ = lifts;
}
/// Along the plane at its height, or straight up and down. The whole way counts from where the hand has taken
/// it, not from step to step: each step is rounded to a millimeter, and the lid or a wall may stop one of two
/// that are linked and not the other. So a hand that comes back finds both where they were.
void Stage::drag_mic(Spot p, bool lifts) {
  if (lifts != lifts_) hold_mic(from_, lifts);
  output::Vec3 place = mic_was_;
  if (lifts) {
    place.z += static_cast<double>((mic_hand_.y - p.y) * piano_.meters_per_point());
  } else {
    const auto high = static_cast<float>(place.z);
    const std::optional<Place> was = piano_.at(mic_hand_, high), is = piano_.at(p, high);
    if (!was || !is) return;
    place.x += static_cast<double>(is->x - was->x), place.y += static_cast<double>(is->y - was->y);
    if (!std::isfinite(place.x) || !std::isfinite(place.y)) return;  // at the horizon
  }
  hands_.move_mic(mics_were_, scene_.mic, place);
}
/// As if it had let go, but there is nothing to tell.
void Stage::lose_mic() {
  if (grip_ != Grip::mic) return;
  grip_ = Grip::none, piano_.hold(false);
}

/// A note is tuned only now, because every new tuning builds the piano anew; and only if it lies elsewhere
/// than before, because a note that is moved by hand makes a scale of its own of whatever temperament there
/// was.
void Stage::mouseUp(const juce::MouseEvent& e) {
  drop();
  const Grip had = std::exchange(grip_, Grip::none);
  if (had == Grip::ring) piano_.let_ring_go();
  if (had == Grip::mic) piano_.hold(false), hands_.let_go();
  if (had == Grip::note && note_way_ != note_was_) hands_.tune(scene_.note, note_way_);
  point_at(place_of(e));
  wake();
}

}  // namespace bdsm::plugin::piano
