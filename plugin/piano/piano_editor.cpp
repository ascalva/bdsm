// -- Plugin / PianoEditor: its parts, made, laid out and kept up to date ------------------------------------
// OBJECT:    PianoEditor (piano_editor.hpp).
// INVARIANT: that header's.
// ENFORCED:  test: as piano_editor.hpp says.
// SEE:       piano_editor.hpp (the window, and who changes what).

#include "piano_editor.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <numeric>
#include <utility>

#include "bdsm/engine/grand_piano.hpp"

#include "mic_place.hpp"
#include "piano_plugin.hpp"
#include "state.hpp"

namespace bdsm::plugin::piano {

namespace {

using Box = juce::Rectangle<int>;

// Where everything stands [px].
constexpr int kLeft = 52, kRight = 1248;          ///< the two edges on which everything begins or ends
constexpr int kColumn = kRight - Column::kWidth;  ///< the controls' left edge
constexpr int kTopRow = 14;                       ///< the top line's rows
constexpr int kPartsTop = 58, kPartsFoot = 104;   ///< the parts' names, and the line under them
constexpr float kSentence = 128.0F;               ///< what the part's sentence stands on
constexpr float kSentenceLeft = 100.0F;           ///< and where it begins, behind the number
const Box kStage{kLeft, 140, 836, 500};           ///< the figure
constexpr int kColumnTop = 112;                   ///< the first control
const Box kKeysBox{kLeft, 648, kRight - kLeft, KeyBand::kHeight};
const Box kFoot{kLeft, 822, kRight - kLeft, 28};  ///< the last line,
constexpr float kFootLine = 840.0F;               ///< and what it stands on

constexpr double kDrawnRateHz =
    48000.0;                         ///< whose partials are drawn: at 44.1 kHz they lie at the same places
constexpr float kFarthest = 2.5F;    ///< a microphone so far from a key's strings has the highest stem [m]
constexpr float kMostCents = 55.0F;  ///< and a key so far from equal temperament [cent]
constexpr float kLeastStep = 1.0F / 120.0F,
                kMostStep = 0.1F;  ///< two pictures' distance is taken as so long [s]

/// An index as C++'s arrays want it.
constexpr std::size_t at(int i) { return static_cast<std::size_t>(i); }

/// An energy in words, with the unit that makes a handy number of it.
juce::String joules(double e) {
  const auto digits = [](double x) { return decimal(x, x < 9.995 ? 2 : x < 99.95 ? 1 : 0); };
  if (e >= 1.0) return digits(e) + " J";
  if (e >= 1e-3) return digits(1e3 * e) + " mJ";
  if (e >= 1e-6) return digits(1e6 * e) + utf8(" \xc2\xb5J");
  return e >= 1e-9 ? digits(1e9 * e) + " nJ" : juce::String("nothing");
}
/// A number with its sign, also if that is a plus.
juce::String with_sign(double x, int digits) {
  const juce::String t = decimal(x, digits);
  return x > 0.0 && t.containsAnyOf("123456789") ? "+" + t : t;
}

// ===========================================================================================================
// The buttons of the frame
// ===========================================================================================================

/// One of the six parts: its sign and its name, and a line under the one that is open.
class PartButton final : public juce::Button {
 public:
  static constexpr int kGap = 28;  ///< from one to the next [px]
  /// This part's.
  explicit PartButton(const PartWords& part) : juce::Button(part.name), sign_(part.sign) {
    setTitle(part.name);
    setWantsKeyboardFocus(false);
  }
  /// How wide it is [px].
  [[nodiscard]] int wide() const {
    return juce::roundToInt(kWord + juce::GlyphArrangement::getStringWidth(mono(), getName()));
  }
  /// Its sign and its name, bright while it is open or pointed at, with a line under the open one.
  void paintButton(juce::Graphics& g, bool over, bool) override {
    const juce::Colour ink = color_of(*this, getToggleState() || over ? Ink::line : Ink::soft);
    draw_sign(g, sign_, {11.0F, 23.0F}, 20.0F, ink, 1.2F);
    write(g, getName(), kWord, 27.5F, mono(), ink);
    if (!getToggleState()) return;
    g.setColour(ink);
    g.fillRect(0, getHeight() - 1, getWidth(), 1);
  }

 private:
  static constexpr float kWord = 31.0F;  ///< where the name begins [px]
  Sign sign_;                            ///< the part's
};

/// One of the sides from which the piano can be seen: a word.
class ViewButton final : public juce::Button {
 public:
  /// Called so.
  explicit ViewButton(const juce::String& name) : juce::Button(name) {
    setTitle("seen from " + name);
    setWantsKeyboardFocus(false);
  }
  /// Bright while the piano is seen from there, or while it is pointed at.
  void paintButton(juce::Graphics& g, bool over, bool) override {
    write(g, getName(), 0.0F, 16.0F, mono(),
          color_of(*this, getToggleState() || over ? Ink::line : Ink::soft));
  }
};

/// The look's switch: a circle, half of it full.
class LookButton final : public juce::Button {
 public:
  /// Its name is for whoever has the window read out.
  LookButton() : juce::Button("the other look") {
    setTitle("the other look");
    setWantsKeyboardFocus(false);
  }
  /// A circle with its right half full, in the ink of the look that one has.
  void paintButton(juce::Graphics& g, bool over, bool) override {
    const juce::Rectangle<float> circle(static_cast<float>(getWidth()) - 17.0F, 14.5F, 17.0F, 17.0F);
    juce::Path half;
    half.addPieSegment(circle, 0.0F, juce::MathConstants<float>::pi, 0.0F);
    g.setColour(color_of(*this, over ? Ink::line : Ink::soft));
    g.fillPath(half);
    g.drawEllipse(circle.reduced(0.5F), 1.0F);
  }
};

}  // namespace

/// A line of words that is cut off where its room ends. Its tip has room for all that there is to say.
class PianoEditor::Line final : public juce::Component, public juce::SettableTooltipClient {
 public:
  /// This, and that is the tip; `matters`: somebody ought to read it.
  void say(const juce::String& text, const juce::String& tip, bool matters) {
    setTooltip(tip);
    if (text == text_ && matters == matters_) return;
    text_ = text, matters_ = matters;
    repaint();
  }
  /// The words, as if there were room for all of them.
  [[nodiscard]] const juce::String& text() const noexcept { return text_; }
  /// As much of the words as there is room for.
  void paint(juce::Graphics& g) override {
    write(g, within(mono(), text_, static_cast<float>(getWidth())), 0.0F, kRowBase, mono(),
          color_of(*this, matters_ ? Ink::line : Ink::soft));
  }

 private:
  juce::String text_;     ///< say()'s
  bool matters_ = false;  ///< likewise
};

// ===========================================================================================================
// Made
// ===========================================================================================================

/// The controls have made themselves in JUCE's own look by the time they are here: so at the end all of them
/// hear of this one. Strokes from before the window was open are none that it would show.
PianoEditor::PianoEditor(GrandProcessor& piano)
    : juce::AudioProcessorEditor(piano),
      processor_(piano),
      look_(piano.style()),
      tips_(this),
      hands_(
          {[this](int key, float velocity) {
             const int v = std::clamp(juce::roundToInt(127.0F * velocity), 1, 127);
             processor_.play(
                 {0x90, static_cast<std::uint8_t>(kLowestNote + key), static_cast<std::uint8_t>(v)});
           },
           [this](int key) { processor_.play({0x80, static_cast<std::uint8_t>(kLowestNote + key), 64}); }}),
      stage_(piano.model(), figure_hands()),
      band_(
          hands_, stage_.scene(), [this](float down) { press_pedal(down); },
          piano.wrapperType == juce::AudioProcessor::wrapperType_Standalone),
      strings_(piano),
      hammers_(piano),
      dampers_(piano, [this](float down) { press_pedal(down); }),
      board_(piano),
      mics_(piano, mic_hands()),
      tuning_(piano),
      plays_(std::make_unique<Line>()),
      piano_(
          piano, "piano", {},
          "Which piano it is, by its length from the keys to the tail. Each has its own strings and its own "
          "soundboard, and the microphones go to the same places at the other one. A change builds the piano "
          "anew, which takes some seconds of silence"),
      output_(piano, "output_gain_db", {{}, "output"}, "dB", 1, "The output\xe2\x80\x99s level") {
  setLookAndFeel(&look_);
  setOpaque(true);
  setTitle("BDSM Piano");
  setWantsKeyboardFocus(band_.letters());
  addMouseListener(this, true);  // what is clicked in it: mouseDown()
  make_top(), make_parts(), make_views();
  addAndMakeVisible(stage_);
  stage_.setBounds(kStage);
  addAndMakeVisible(band_);
  band_.setBounds(kKeysBox);
  for (int p = 0; p < kPartCount; ++p) {
    Column& c = column(static_cast<Part>(p));
    addChildComponent(c);
    c.setBounds(kColumn, kColumnTop, Column::kWidth, Column::kRows * kRowHigh);
  }

  for (int k = 0; k < kKeys; ++k) struck_[at(k)] = processor_.keys_down().struck(kLowestNote + k);
  setSize(kWidth, kHeight);
  show(piano.mics());
  choose(0);
  open(Part::board);
  look();
  wear(piano.style());
  startTimerHz(kLooksPerS);
}

/// The controls let go of the look before it goes. The keys go up by themselves, with band_, stage_ and
/// hands_; the pedal only if a hand here was the last to move it. Some hosts close a window by a key while
/// the mouse still has something in it: so the host is told whether the button is down or not.
PianoEditor::~PianoEditor() {
  stopTimer();
  tell_host(true);
  band_.let_go();
  if (pedal_) press_pedal(0.0F);
  setLookAndFeel(nullptr);
}

/// The longest words that all goes well with, "the full soundboard with the metal in the bass, four
/// microphones", take 501 px.
void PianoEditor::make_top() {
  addAndMakeVisible(piano_.row);
  piano_.row.setTitle("piano");
  piano_.row.setBounds(240, kTopRow, 128, kRowHigh);
  addAndMakeVisible(*plays_);
  plays_->setBounds(396, kTopRow, 520, kRowHigh);
  addAndMakeVisible(output_.row);
  output_.row.setBounds(kColumn, kTopRow, Column::kWidth, kRowHigh);
}

/// One after the other, each as wide as its name.
void PianoEditor::make_parts() {
  int x = kLeft;
  for (int p = 0; p < kPartCount; ++p) {
    auto button = std::make_unique<PartButton>(kParts[at(p)]);
    button->setBounds(x, kPartsTop, button->wide(), kPartsFoot - kPartsTop);
    x += button->wide() + PartButton::kGap;
    button->onClick = [this, p] { open(static_cast<Part>(p)); };
    addAndMakeVisible(*button);
    parts_[at(p)] = std::move(button);
  }
}

/// The views stand from the right to the left, the last one at the figure's edge.
void PianoEditor::make_views() {
  style_ = std::make_unique<LookButton>();
  style_->setTooltip("Black on white, or white on black. The project keeps it");
  style_->setBounds(kRight - 34, kPartsTop, 34, kPartsFoot - kPartsTop - 1);
  style_->onClick = [this] {
    const Style other = look_.style() == Style::black ? Style::white : Style::black;
    processor_.set_style(other);
    wear(other);
    untold_ = true;
  };
  addAndMakeVisible(*style_);

  constexpr std::array<const char*, 4> kNames{"slant", "above", "front", "side"};
  constexpr std::array<PianoFigure::Look, 4> kLooks{PianoFigure::kSlant, PianoFigure::kAbove,
                                                    PianoFigure::kFront, PianoFigure::kSide};
  int right = kStage.getRight();
  for (int i = 3; i >= 0; --i) {
    auto button = std::make_unique<ViewButton>(kNames[at(i)]);
    const int wide =
        juce::roundToInt(std::ceil(juce::GlyphArrangement::getStringWidth(mono(), kNames[at(i)])));
    button->setBounds(right - wide, juce::roundToInt(kSentence) - 16, wide, 22);
    right -= wide + 18;
    button->onClick = [this, i, to = kLooks[at(i)]] {
      stage_.look_from(to);
      for (int n = 0; n < 4; ++n) views_[at(n)]->setToggleState(n == i, juce::dontSendNotification);
    };
    addChildComponent(*button);
    views_[at(i)] = std::move(button);
  }
  views_[0]->setToggleState(true, juce::dontSendNotification);
  // Turned by hand it is seen from none of them.
  stage_.on_turned = [this] {
    for (const auto& view : views_) view->setToggleState(false, juce::dontSendNotification);
  };
}

/// A microphone's whole way counts from `from`, how they all were when the hand took it (stage.cpp).
Stage::Hands PianoEditor::figure_hands() {
  return {[this](int key, float velocity) { hands_.press(key, velocity); },
          [this](int key) { hands_.release(key); },
          [this](float down) { press_pedal(down); },
          [this](int mic) { choose(mic); },
          [this](const MicSetup& from, int mic, output::Vec3 place) {
            give(moved_to(from, mic, place, [this](output::Vec3 p) { return processor_.allowed(p); }));
          },
          [this] { tell_host(); },
          [this](int note, float cents) {
            const auto now = [this](int key) { return cents_[at(key)]; };
            constexpr int kC4 = 39;
            const double from = 100.0 * note + now(kC4 + note) - now(kC4);
            if (std::isfinite(from)) tuning_.move_note(note, static_cast<double>(cents) - from);
            new_tuning_ = true;  // also if the strings cannot have it: then the note goes back
          }};
}
/// The rows ask the processor where a microphone may stand, as the figure does.
MicColumn::Hands PianoEditor::mic_hands() {
  return {[this](const MicSetup& setup) { give(setup); }, [this](int mic) { choose(mic); },
          [this](output::Vec3 place) { return processor_.allowed(place); }};
}

// ===========================================================================================================
// What a hand does
// ===========================================================================================================

/// Each has its own type, so they are no array.
Column& PianoEditor::column(Part part) noexcept {
  switch (part) {
    case Part::strings:
      return strings_;
    case Part::hammers:
      return hammers_;
    case Part::dampers:
      return dampers_;
    case Part::mics:
      return mics_;
    case Part::tuning:
      return tuning_;
    case Part::board:
      break;
  }
  return board_;
}

/// All six columns lie at one place, and one of them is seen. Only two figures show the piano from outside,
/// so only they have the four views.
void PianoEditor::open(Part part) {
  stage_.show(part);
  for (int p = 0; p < kPartCount; ++p) {
    const bool is = static_cast<Part>(p) == part;
    column(static_cast<Part>(p)).setVisible(is);
    parts_[at(p)]->setToggleState(is, juce::dontSendNotification);
  }
  for (const auto& view : views_) view->setVisible(part == Part::board || part == Part::mics);
  repaint();
}

/// To the processor, which has the engine and its helpers told at once, and to every part of the window.
void PianoEditor::give(const MicSetup& setup) {
  show(setup);
  processor_.set_mics(setup);
  untold_ = true;
}

/// Not at every step of a hand on its way: thirty times a second would be too often for some hosts.
void PianoEditor::tell_host(bool at_once) {
  if (!untold_ || (isMouseButtonDownAnywhere() && !at_once)) return;
  untold_ = false;
  processor_.updateHostDisplay(
      juce::AudioProcessorListener::ChangeDetails{}.withNonParameterStateChanged(true));
}

/// Without a word to anybody.
void PianoEditor::show(const MicSetup& setup) {
  setup_ = setup;
  mics_.show(setup);
  stage_.scene().mics = setup;
  stage_.wake();
}
/// By a hand on its row or in the figure: either way both show it.
void PianoEditor::choose(int mic) {
  mics_.choose(mic);
  stage_.scene().mic = mic;
  stage_.wake();
}

/// Every control asks for its grays again.
void PianoEditor::wear(Style style) {
  look_.use(style);
  sendLookAndFeelChange();
}

/// MIDI's controller 64, in its 128 steps, and each of them once. A place that nobody has heard of is told
/// again.
void PianoEditor::press_pedal(float down) {
  const int value = std::clamp(juce::roundToInt(127.0F * down), 0, 127);
  if (pedal_ == value && has_pedal()) return;
  pedal_ = value, pedal_came_ = false, pedal_waits_ = 0;
  processor_.play({0xB0, 64, static_cast<std::uint8_t>(value)});
}

// ===========================================================================================================
// What has changed elsewhere
// ===========================================================================================================

/// The strokes come before the motion's next step, so that a stroke is seen in the first picture after it.
void PianoEditor::look() {
  const double now = juce::Time::getMillisecondCounterHiRes();
  const float after = std::clamp(static_cast<float>(0.001 * (now - looked_ms_)), kLeastStep, kMostStep);
  looked_ms_ = now;
  if (processor_.style() != look_.style()) wear(processor_.style());
  if (const PianoModel model = processor_.model(); strung_ != model) use(model);
  look_at_words();
  look_at_mics();
  look_at_settings();
  look_at_tuning();
  look_at_hands();
  look_at_strings(after);
  stage_.step(after);
  band_.show(over_keys());
  band_.look();
  tell_host();
  take_focus();
}

/// Its lines, its hammers and dampers, and how high its partials lie: all from the numbers that it is built
/// from.
void PianoEditor::use(PianoModel model) {
  strung_ = model;
  stage_.use(model);
  strings_.use(model), board_.use(model);
  const PianoSpec spec = engine::GrandPiano::spec_of(model)(kDrawnRateHz);
  equal_ = partial_pitches(spec);
  new_tuning_ = true;
  Scene& scene = stage_.scene();
  for (int k = 0; k < kKeys; ++k) {
    scene.hammer_kg[at(k)] = static_cast<float>(spec.keys[at(k)].key.hammer.mass_kg);
    scene.struck_at[at(k)] = static_cast<float>(spec.keys[at(k)].key.hammer.strike_position);
  }
  scene.damped.fill(false);
  for (int d = 0; d < spec.control.num_dampers; ++d)
    scene.damped[at(spec.control.damper_key[d] - kLowestNote)] = true;
}

/// What plays, without the piano's name if the menu beside it says the same; or what somebody ought to do
/// about it, which is then of more use.
void PianoEditor::look_at_words() {
  const juce::String all = to_juce(processor_.what_plays()), advice = to_juce(processor_.advice());
  const juce::String name = to_juce(kGrandNames[static_cast<std::size_t>(processor_.model())]) + ", ";
  const bool as_asked = juce::roundToInt(value_of("piano")) == static_cast<int>(processor_.model());
  const juce::String board = as_asked && all.startsWith(name) ? all.substring(name.length()) : all;
  if (all.isEmpty())
    plays_->say("nothing yet: the host has not begun", {}, false);
  else
    plays_->say(advice.isEmpty() ? board : advice,
                "Plays: " + all + (advice.isEmpty() ? juce::String() : ". " + advice), advice.isNotEmpty());
  // What the project asks for decides, and not what plays: a hand may choose before the piano is there.
  strings_.allow_metal(board_.chosen() == static_cast<int>(engine::piano::Soundboard::full));
}

/// Another setup than the last one comes from a project, or from whoever else has set it: the window's own
/// hands have already gone through show().
void PianoEditor::look_at_mics() {
  if (const MicSetup now = processor_.mics(); !(now == setup_)) stage_.lose_mic(), show(now);
  if (const std::optional<BoardShape> board = processor_.shape(); board) mics_.show_plan(board->plan);
  MicColumn::Outputs used{};
  for (std::size_t o = 0; o < used.size(); ++o)
    used[o] = processor_.getChannelCountOfBus(false, static_cast<int>(o)) > 0;
  mics_.show_used(used);

  Scene& scene = stage_.scene();
  const bool play = processor_.has_mics();
  bool news = std::exchange(scene.mics_play, play) != play;
  for (int m = 0; m < engine::MicRig::kMics; ++m) {
    const std::optional<output::MicHeard> heard = processor_.heard(m);
    const std::optional<output::Vec3> place = heard ? std::optional(heard->setting.place) : std::nullopt;
    std::optional<output::Vec3>& was = scene.heard[at(m)];
    const bool same = was.has_value() == place.has_value() &&
                      (!place || (was->x == place->x && was->y == place->y && was->z == place->z));
    if (!same) was = place, news = true;
  }
  if (news) stage_.wake();
}

/// The curves from the hand to the hammers and the dampers, as ADR-0011 has them. The dampers' begins and
/// ends between the pedal's two ends: near them the engine moves its middle inwards
/// (GrandPiano::give_half_pedal), and so does this.
void PianoEditor::look_at_settings() {
  const std::array<float, 8> now{value_of("hammer_speed_min_mps"), value_of("hammer_speed_max_mps"),
                                 value_of("touch_gamma"),          value_of("half_pedal_bite"),
                                 value_of("half_pedal_width"),     value_of("damper_strength_scale"),
                                 value_of("damper_ramp_min_s"),    value_of("damper_ramp_max_s")};
  if (std::exchange(settings_, now) == now) return;
  Scene& scene = stage_.scene();
  scene.touch.v_min_mps = static_cast<double>(now[0]), scene.touch.v_max_mps = static_cast<double>(now[1]);
  scene.touch.gamma = static_cast<double>(now[2]);
  const double half = 0.5 * static_cast<double>(now[4]);
  scene.lift.width = 2.0 * half;
  scene.lift.bite = std::fmin(std::fmax(static_cast<double>(now[3]), half), 1.0 - half);
  scene.damper_strength = now[5], scene.damper_fall_s = std::sqrt(now[6] * now[7]);
  stage_.wake();
}

/// While a hand moves a note the stage has its own idea of it, and the processor's stays as it is.
void PianoEditor::look_at_tuning() {
  tuning_.look();
  const KeyCents now = processor_.cents();
  const auto same = [](double a, double b) { return a == b || (std::isnan(a) && std::isnan(b)); };
  if (!std::exchange(new_tuning_, false) && std::equal(now.begin(), now.end(), cents_.begin(), same)) return;
  cents_ = now;
  pitches_ = retuned(equal_, now);
  stage_.strings().tune(pitches_);
  Scene& scene = stage_.scene();
  constexpr int kC4 = 39;
  for (int n = 0; n < 12; ++n) {
    const double off = now[at(kC4 + n)] - now[kC4];
    scene.cents[at(n)] = static_cast<float>(100.0 * n + (std::isfinite(off) ? off : 0.0));
  }
  scene.a4_hz =
      static_cast<float>(440.0 * std::exp2((std::isfinite(now[kKeyA4]) ? now[kKeyA4] : 0.0) / 1200.0));
  stage_.wake();
}

/// A pedal that a hand here has moved is its own until the audio thread has heard of it and then tells of
/// another place: somebody else has moved it. While nobody has heard of it, it isn't forgotten either: the
/// message may only be waiting for a host that stands still, and then the pedal has to go up with the window.
void PianoEditor::look_at_hands() {
  const KeysDown& keys = processor_.keys_down();
  const KeysDown::Bits bits = keys.now();
  Scene& scene = stage_.scene();
  bool news = false;
  for (int k = 0; k < kKeys; ++k) {
    const int note = kLowestNote + k;
    const bool down = (bits[at(note / 64)] >> (note % 64) & 1U) != 0;
    news |= std::exchange(scene.held[at(k)], down) != down;
    const std::uint32_t stroke = keys.struck(note);
    if (std::exchange(struck_[at(k)], stroke) == stroke) continue;
    stage_.strings().strike(k, scene.speed_at(static_cast<float>(KeysDown::velocity_of(stroke)) / 127.0F));
    band_.struck(k);
    news = true;
  }
  const int pedal = keys.pedal_value();
  if (pedal_ == pedal)
    pedal_came_ = true;
  else if (pedal_came_)
    pedal_.reset(), pedal_came_ = false;
  else
    pedal_waits_ = std::min(pedal_waits_ + 1, kPatience);
  const float down = static_cast<float>(has_pedal() ? *pedal_ : pedal) / 127.0F;
  dampers_.show_pedal(down);
  news |= std::exchange(scene.pedal, down) != down;
  if (news) stage_.wake();
}

/// The figures and the foot take the same energies. The partials in the column are those of the key that the
/// pointer is on, in the figure or over the keys, or else of the one that was played last.
void PianoEditor::look_at_strings(float after_s) {
  processor_.look_at_partials(energies_);
  StringMotion& motion = stage_.strings();
  motion.hear(energies_);
  const KeyLevels keys = key_energies(energies_);
  key_scale_.follow(keys, after_s), partial_scale_.follow(energies_, after_s);
  if (part() == Part::strings) {
    const int over = stage_.scene().over, key = over >= 0 ? over : band_.key();
    strings_.stems().show(key, pitches_[at(key)], energies_[at(key)], partial_scale_);
  }
  const GrandShape& piano = *stage_.scene().piano;
  int sounding = 0;
  for (int k = 0; k < kKeys; ++k)
    if (motion.loud(k) >= StringMotion::kSounds) sounding += piano.strings[at(k)].count;
  const double all = std::accumulate(keys.begin(), keys.end(), 0.0);
  const std::array<juce::String, 2> foot{juce::String(1e3 * all, 1),
                                         juce::String(sounding) + " of " + juce::String(piano.all_strings)};
  if (foot == foot_) return;
  foot_ = foot;
  repaint(kFoot);
}

/// One value for each part: what its figure shows, key by key.
OverKeys PianoEditor::over_keys() {
  const Scene& scene = stage_.scene();
  const StringMotion& motion = stage_.strings();
  OverKeys over;
  const auto fill = [&over](auto&& part_of) {
    for (int k = 0; k < kKeys; ++k) over.part[at(k)] = static_cast<float>(part_of(k));
  };
  switch (part()) {
    case Part::strings:
      over.name = "energy", over.hint = utf8("what each key\xe2\x80\x99s strings hold now");
      fill([&](int k) { return key_scale_.brightness(motion.energy_j(k)); });
      over.say = [&motion](int k) { return joules(static_cast<double>(motion.energy_j(k))); };
      break;
    case Part::hammers:
      over.name = "last stroke", over.hint = "how fast the hammer flew";
      fill([&](int k) { return motion.speed_mps(k) / static_cast<float>(scene.touch.v_max_mps); });
      over.say = [&motion](int k) {
        const float v = motion.speed_mps(k);
        return v > 0.0F ? juce::String(v, 2) + " m/s" : juce::String("not struck yet");
      };
      break;
    case Part::dampers:
      over.name = "dampers", over.hint = "how far each is off its strings";
      fill([&](int k) { return scene.lifted(k); });
      over.say = [&scene](int k) -> juce::String {
        if (!scene.damped[at(k)]) return "has no damper";
        const float up = scene.lifted(k);
        if (up <= 0.0F) return "on its strings";
        return up >= 1.0F ? juce::String("off its strings")
                          : juce::String(juce::roundToInt(100.0F * up)) + " % off";
      };
      break;
    case Part::board:
      over.name = "how the board moves under each string", over.base = 0.5F;
      fill([&](int k) { return 0.5F + 0.5F * std::tanh(stage_.board().height_at_key(k) / 0.1F); });
      over.say = [&motion](int k) {
        return motion.loud(k) >= StringMotion::kSounds ? juce::String("sounding") : juce::String();
      };
      break;
    case Part::mics: {
      // Sound goes 343 m in a second.
      const output::Vec3 mic = setup_.stand(scene.mic).at.place;
      const auto away = [&scene, mic](int k) {
        const Place on = scene.piano->strings[at(k)].bridge;
        return std::hypot(static_cast<float>(mic.x) - on.x, static_cast<float>(mic.y) - on.y,
                          static_cast<float>(mic.z));
      };
      over.name = "from " + juce::String(kMicSigns[at(scene.mic)]) + " to each key";
      over.hint = "to where its strings meet the bridge";
      fill([&](int k) { return away(k) / kFarthest; });
      over.say = [away](int k) {
        return juce::String(away(k), 2) + " m   " + juce::String(1000.0F * away(k) / 343.0F, 1) + " ms";
      };
      break;
    }
    case Part::tuning:
      over.name = "cents from equal", over.hint = "how far each key is from equal steps around A4",
      over.base = 0.5F;
      fill([&](int k) {
        return 0.5F + 0.5F * static_cast<float>(cents_[at(k)] - cents_[kKeyA4]) / kMostCents;
      });
      over.say = [this](int k) -> juce::String {
        if (!std::isfinite(cents_[at(k)])) return utf8("doesn\xe2\x80\x99t play");
        const double hz = 440.0 * std::exp2((100.0 * (k - kKeyA4) + cents_[at(k)]) / 1200.0);
        return juce::String(hz, 1) + " Hz   " + with_sign(cents_[at(k)] - cents_[kKeyA4], 1) + " cents";
      };
      break;
  }
  return over;
}

/// In the parameter's own unit. One that this build doesn't have is 0.
float PianoEditor::value_of(const char* id) const {
  const juce::RangedAudioParameter* const p = processor_.host_param(id);
  return p == nullptr ? 0.0F : p->convertFrom0to1(p->getValue());
}
/// All of it, also what the line has no room for.
juce::String PianoEditor::says() const { return plays_->text(); }

// ===========================================================================================================
// The frame
// ===========================================================================================================

/// The figure, the keys and the rows paint themselves; this is what stands between them.
void PianoEditor::paint(juce::Graphics& g) {
  g.fillAll(color_of(*this, Ink::ground));
  const juce::Colour line = color_of(*this, Ink::line), word = color_of(*this, Ink::word);
  const juce::Colour soft = color_of(*this, Ink::soft);
  const auto wide = [](const juce::Font& f, const juce::String& t) {
    return juce::GlyphArrangement::getStringWidth(f, t);
  };
  constexpr float kBase = static_cast<float>(kTopRow) + kRowBase, kFrom = static_cast<float>(kLeft);

  const juce::Font title = serif(27.0F).withExtraKerningFactor(0.2F);
  write(g, "BDSM", kFrom, kBase, title, line);
  write(g, "piano", kFrom + wide(title, "BDSM") + 4.0F, kBase, italic(22.0F), soft);

  g.setColour(color_of(*this, Ink::dim));
  g.fillRect(kLeft, kPartsFoot - 1, kRight - kLeft, 1);
  const PartWords& part = words_of(this->part());
  write(g, part.number, kFrom, kSentence, serif(15.0F), word);
  write(g, utf8(part.sentence), kSentenceLeft, kSentence, mono(), soft);

  // The foot: a quantity, a count, and what all of it obeys.
  float x = kFrom;
  const auto say = [&](const juce::String& text, const juce::Font& font, juce::Colour ink, float gap) {
    write(g, text, x, kFootLine, font, ink);
    x += wide(font, text) + gap;
  };
  say("H", italic(18.0F), word, 8.0F);
  say(foot_[0], mono(), line, 6.0F), say("mJ in the strings", mono(), soft, 36.0F);
  say(foot_[1], mono(), line, 8.0F), say("strings sounding", mono(), soft, 0.0F);
  write(g, utf8("\xe1\xba\x8b = (J \xe2\x88\x92 R) \xe2\x88\x87H(x) + G u"), static_cast<float>(kRight),
        kFootLine, italic(18.0F), word, juce::Justification::right);
}

// ===========================================================================================================
// The letters of the computer's keyboard
// ===========================================================================================================

/// A click beside a field ends the typing in it, as Return does. JUCE by itself would leave the field its
/// focus if nothing at the click's place wants it, and in a host nothing here does.
void PianoEditor::mouseDown(const juce::MouseEvent& e) {
  const auto* const field = dynamic_cast<const juce::TextEditor*>(getCurrentlyFocusedComponent());
  if (field != nullptr && isParentOf(field) && e.eventComponent != field &&
      !field->isParentOf(e.eventComponent))
    unfocusAllComponents();
}

/// Only in the window in front, and never from a part of it that has the focus, such as a field that is being
/// typed in.
void PianoEditor::take_focus() {
  if (!band_.letters() || !isShowing()) return;
  const juce::Component* const has = getCurrentlyFocusedComponent();
  const juce::ComponentPeer* const window = getPeer();
  if (window != nullptr && window->isFocused() && (has == nullptr || has->isParentOf(this)))
    grabKeyboardFocus();
}
/// Those that nobody nearer to the focus has wanted.
bool PianoEditor::keyPressed(const juce::KeyPress& key) { return band_.letter(key); }
/// JUCE tells only that something has changed. While somebody types a number no letter plays.
bool PianoEditor::keyStateChanged(bool) {
  if (dynamic_cast<const juce::TextEditor*>(getCurrentlyFocusedComponent()) != nullptr) return false;
  return band_.letters_changed([](int code) { return juce::KeyPress::isKeyCurrentlyDown(code); });
}
/// The letters go somewhere else from now on, and nobody would hear of their end.
void PianoEditor::focusLost(FocusChangeType) { band_.let_go(); }

}  // namespace bdsm::plugin::piano
