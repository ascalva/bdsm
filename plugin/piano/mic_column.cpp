// -- Plugin / MicColumn: its rows, and what a hand does -----------------------------------------------------
// OBJECT:    MicColumn (mic_column.hpp).
// INVARIANT: that header's.
// ENFORCED:  test: as mic_column.hpp says.
// SEE:       mic_column.hpp (what a pair has in common, and what is each one's own).

#include "mic_column.hpp"

#include <algorithm>
#include <cmath>
#include <optional>
#include <string>
#include <utility>

#include "pattern.hpp"
#include "state.hpp"

namespace bdsm::plugin::piano {

namespace {

using engine::MicSpot;
using engine::MicStand;
using output::MicKind;
constexpr auto kQuiet = juce::dontSendNotification;

/// The listed places as the menu has them, in MicSpot's order.
constexpr std::array<const char*, engine::kMicSpots> kSpotNames{"hammers",  "tail",   "open side",
                                                                "audience", "player", "under"};
/// The ways to count the travel times as the menu has them, in MicTravel's order. (A project keeps shorter
/// names, kMicTravelNames, which never change.)
constexpr std::array<const char*, engine::kMicTravels> kDelays{"from the nearest", "as in the room", "none"};

constexpr double kPiHalf = 90.0;  ///< a right angle [degrees]

/// A line from `least` to `most` that is fine around `middle`, within `fine` to each side, and coarser the
/// farther away: the way along it goes with the inverse hyperbolic sine of the distance.
juce::NormalisableRange<double> lens(double least, double most, double middle, double fine) {
  const double low = std::asinh((least - middle) / fine), all = std::asinh((most - middle) / fine) - low;
  return {least, most,
          [=](double from, double to, double part) {
            return std::clamp(middle + fine * std::sinh(low + part * all), from, to);
          },
          [=](double, double, double value) {
            return std::clamp((std::asinh((value - middle) / fine) - low) / all, 0.0, 1.0);
          }};
}

/// A pan in words: "left", "30 right", "middle".
juce::String pan_text(double pan) {
  const int part = juce::roundToInt(100.0 * std::abs(pan));
  const char* const side = pan < 0.0 ? "left" : "right";
  if (part == 0) return "middle";
  return part == 100 ? juce::String(side) : juce::String(part) + " " + side;
}
/// And back; a number by itself is one to the right, or with a minus sign to the left.
std::optional<double> pan_of(const juce::String& text) {
  const juce::String t = text.trim().toLowerCase().replaceCharacter(0x2212, '-').replaceCharacter(',', '.');
  if (t == "m" || t == "middle" || t == "c" || t == "center") return 0.0;
  const juce::String number = t.initialSectionContainingOnly("+-0123456789."),
                     side = t.substring(number.length()).trim();
  const bool left = side == "l" || side == "left", right = side == "r" || side == "right";
  if (!left && !right && side.isNotEmpty() && side != "%") return std::nullopt;
  if (number.isEmpty()) return left ? std::optional(-1.0) : right ? std::optional(1.0) : std::nullopt;
  if (!number.containsAnyOf("0123456789")) return std::nullopt;
  return 0.01 * number.getDoubleValue() * (left ? -1.0 : 1.0);
}

/// The spot of this piano at which a microphone stands and looks as the list has it, or -1.
int spot_of(const output::MicSetting& s, const engine::PianoPlan& plan) {
  const std::optional<engine::MicListed> at = engine::listed_at(s.place, plan);
  return at && engine::place_at(at->spot, at->side, plan).aim == s.aim ? static_cast<int>(at->spot) : -1;
}

/// The direction with these angles, with parts that a project can hold exactly.
output::Vec3 direction(double tilt, double turn) {
  const double t = juce::degreesToRadians(tilt), p = juce::degreesToRadians(turn);
  return rounded({std::sin(t) * std::cos(p), std::sin(t) * std::sin(p), -std::cos(t)}, 1.0e4);
}
/// An angle between -180 and 180 degrees.
double around(double turn) { return std::remainder(turn, 360.0); }

}  // namespace

// ===========================================================================================================
// What a hand does
// ===========================================================================================================

/// The setup that show() had last is the one that everybody has. Whatever comes of the hand's wish, the rows
/// then say what is.
template <class F>
void MicColumn::change(F&& f) {
  MicSetup to = now_.setup;
  f(to);
  goes_on_ = tilt_.held() || turned_.held() ||
             std::any_of(measures_.begin(), measures_.end(), [](const SlideRow& row) { return row.held(); });
  if (to == now_.setup)
    show(to);
  else
    hands_.give(to);
  goes_on_ = false;
}
/// MicSetup knows who is linked with whom.
template <class F>
void MicColumn::change_pair(F&& f) {
  change([&](MicSetup& to) { to.both(mic_, [&f](MicStand& s, int) { f(s); }); });
}

/// The overview's rule.
void MicColumn::go_to(MicSpot spot) {
  change([&](MicSetup& to) {
    const bool alone = !to.is_linked(mic_) && !to.stand(mic_ ^ 1).on;
    to.both(mic_, [&](MicStand& s, int m) {
      const engine::MicPlace there = engine::place_at(spot, alone ? 0 : m % 2 == 0 ? -1 : 1, plan_);
      s.at.place = there.place, s.at.aim = there.aim;
    });
  });
}

/// The other two measures are as they were when the hand came, also if the lid has since pushed the
/// microphone aside on its way.
void MicColumn::move(std::size_t i) {
  output::Vec3 wish = measured(from_.setup.stand(mic_).at.place, plan_);
  (i == 0 ? wish.x : i == 1 ? wish.y : wish.z) = 0.001 * measures_[i].getValue();
  change([&](MicSetup& to) { to = moved_to(from_.setup, mic_, placed(wish, plan_), hands_.allowed); });
}

/// The partner by as much as this one.
void MicColumn::aim() {
  const Angles was = from_.angles_of(mic_);
  const double tilt = tilt_.getValue(), turn = turned_.getValue();
  change([&](MicSetup& to) {
    to.both(mic_, [&](MicStand& s, int m) {
      const Angles own = from_.angles_of(m);
      const double t = m == mic_ ? tilt : std::clamp(own.tilt + tilt - was.tilt, 0.0, 2.0 * kPiHalf);
      const double p = m == mic_ ? turn : around(own.turn + turn - was.turn);
      now_.turns[static_cast<std::size_t>(m)] = p;
      s.at.aim = direction(t, p);
    });
  });
}

/// A direction that is all but vertical has none to the side.
MicColumn::Angles MicColumn::State::angles_of(int mic) const {
  const output::Vec3 a = setup.stand(mic).at.aim;
  const double flat = std::hypot(a.x, a.y);
  const double turn = flat > 1e-3 * std::abs(a.z) ? juce::radiansToDegrees(std::atan2(a.y, a.x))
                                                  : turns[static_cast<std::size_t>(mic)];
  return {juce::radiansToDegrees(std::atan2(flat, -a.z)), turn};
}

// ===========================================================================================================
// Made
// ===========================================================================================================

/// All rows of all pages are made here and stay; a page that is turned to only shows its own.
MicColumn::MicColumn(EngineProcessor& processor, Hands hands)
    : processor_(processor),
      hands_(std::move(hands)),
      mics_({{kMicSigns[0], PickRow::Mark::disc, "The left one of the pair A"},
             {kMicSigns[1], PickRow::Mark::disc, "The right one of the pair A"},
             {kMicSigns[2], PickRow::Mark::square, "The left one of the pair B"},
             {kMicSigns[3], PickRow::Mark::square, "The right one of the pair B"}}),
      pages_({{"place", PickRow::Mark::none, "Where it stands, and which way it looks"},
              {"sound", PickRow::Mark::none, "What it is, and how loud"},
              {"outputs", PickRow::Mark::none, "Where its sound goes"}}),
      spot_({{}, "at"}),
      measures_{SlideRow({"x", "from the hammers"}, "mm", 0), SlideRow({"y", "from the bass side"}, "mm", 0),
                SlideRow({"z", "over the board"}, "mm", 0)},
      tilt_({utf8("\xce\xb8"), "tilted"}, utf8("\xc2\xb0"), 0),
      turned_({utf8("\xcf\x86"), "turned"}, utf8("\xc2\xb0"), 0),
      linked_({{}, "linked"}),
      kind_({{}, "kind"}),
      pattern_({"P", "pattern"}, {}, 2),
      level_{SlideRow({"g", "level"}, "dB", 1), nullptr},
      pan_{SlideRow({"p", "left, right"}, {}, 0), nullptr},
      trim_{SlideRow({utf8("\xcf\x84"), "later by"}, "ms", 2), nullptr},
      on_({{}, "switched on"}),
      mute_({{}, "muted"}),
      solo_({{}, "solo"}),
      flipped_({{}, "upside down"}),
      to_{FlagRow({{}, {}}), FlagRow({{}, {}}), FlagRow({{}, {}}), FlagRow({{}, {}}), FlagRow({{}, {}})},
      travel_({{}, "distance delay"}),
      even_({{}, "as loud anywhere"}) {
  mics_.on_pick = [this](int m) { hands_.choose(m); };
  pages_.on_pick = [this](int p) { turn_to(static_cast<Page>(p)); };
  add(mics_), add(pages_);
  make_place(), make_sound(), make_outputs();
  lay_lines();
  attach();
  show_used({true, false, false, false, false});
  show(now_.setup);
  turn_to(Page::place);
}

/// The three measures and the two angles say one thing each, but every one of them moves a whole microphone:
/// move() and aim() read all the rows that belong together.
void MicColumn::make_place() {
  for (std::size_t i = 0; i < kSpotNames.size(); ++i) spot_.addItem(kSpotNames[i], static_cast<int>(i) + 1);
  spot_.setTextWhenNothingSelected("by hand");
  spot_.setTooltip("A listed place; or take the microphone in the picture");
  spot_.onChange = [this] {
    if (spot_.getSelectedItemIndex() >= 0) go_to(static_cast<MicSpot>(spot_.getSelectedItemIndex()));
  };
  constexpr std::array<const char*, 3> kTips{
      "X: along the strings, from the line in which the hammers strike",
      "Y: across, from the outside of the case at the bass", "Z: up from the soundboard"};
  for (std::size_t i = 0; i < measures_.size(); ++i) {
    SlideRow& row = measures_[i];
    row.setTooltip(juce::String(kTips[i]) +
                   ". A double click on the number, and you can type one, in any unit");
    // "45.5 cm" and "0,455 m" are the same as "455".
    row.read_by([](const juce::String& text) -> std::optional<double> {
      const std::optional<double> meters = meters_of(text);
      return meters ? std::optional(1000.0 * *meters) : std::nullopt;
    });
    row.onValueChange = [this, i] { move(i); };
  }
  tilt_.setTooltip(
      "How far it is tilted from looking straight down: at 90 it looks along the board, at 180 up");
  tilt_.range(0.0, 2.0 * kPiHalf, 0.0);
  turned_.setTooltip("Which way it is tilted: 0 toward the tail, 90 toward the treble side, -90 the bass");
  turned_.range(-2.0 * kPiHalf, 2.0 * kPiHalf, 0.0);
  tilt_.onValueChange = turned_.onValueChange = [this] { aim(); };
  // The next hand's way begins where this one's has ended.
  for (SlideRow* const row : {&measures_[0], &measures_[1], &measures_[2], &tilt_, &turned_})
    row->onDragEnd = [this] { from_ = now_; };
  linked_.setTooltip("The two of a pair move, turn and change their kind together");
  linked_.onClick = [this] {
    change(
        [this](MicSetup& to) { to.linked[static_cast<std::size_t>(mic_ / 2)] = linked_.getToggleState(); });
  };
  rows_[static_cast<std::size_t>(Page::place)] = {&spot_, &measures_[0], &measures_[1], &measures_[2],
                                                  &tilt_, &turned_,      &linked_};
}

/// Level, pan, trim and mute have no onChange: they are the host's, and attach() links them.
void MicColumn::make_sound() {
  for (std::size_t k = 0; k < kMicKindNames.size(); ++k)
    kind_.addItem(to_juce(kMicKindNames[k]), static_cast<int>(k) + 1);
  kind_.setTooltip("The kind of microphone");
  kind_.onChange = [this] {
    change_pair([this](MicStand& s) { s.at.kind = static_cast<MicKind>(kind_.getSelectedItemIndex()); });
  };
  pattern_.setTooltip(
      "For the ideal kind: at the left end a figure-8, which hears the motion of the air alone, in the "
      "middle a "
      "cardioid, at the right end an omni, which hears the pressure alone. The other kinds have their own");
  pattern_.range(0.0, 1.0, 1.0);
  pattern_.say(pattern_name, [](const juce::String& text) -> std::optional<double> {
    const juce::String t = text.trim().replaceCharacter(',', '.');
    if (t.containsOnly("0123456789.") && t.containsAnyOf("0123456789")) return t.getDoubleValue();
    for (const double p : {1.0, 0.7, 0.5, 0.37, 0.25, 0.0})
      if (pattern_name(p).equalsIgnoreCase(t)) return p;
    return std::nullopt;
  });
  pattern_.onValueChange = [this] {
    // Two decimals: only a hand rounds them, a project may have more.
    change_pair([this](MicStand& s) { s.at.pressure = 0.01 * std::round(100.0 * pattern_.getValue()); });
  };
  level_.row.setTooltip("Its level in the mix");
  pan_.row.setTooltip("Between the loudspeakers");
  pan_.row.say(pan_text, pan_of);
  trim_.row.setTooltip("Heard so much later, or earlier");
  on_.setTooltip("Off: the microphone is not there at all, and the others may be heard sooner for it");
  on_.onClick = [this] { change([this](MicSetup& to) { to.stand(mic_).on = on_.getToggleState(); }); };
  mute_.setTooltip("Mute: not in the mix");
  solo_.setTooltip("Solo: only the microphones with a solo are heard");
  solo_.onClick = [this] { change([this](MicSetup& to) { to.stand(mic_).solo = solo_.getToggleState(); }); };
  flipped_.setTooltip("Polarity: its signal upside down");
  flipped_.onClick = [this] {
    change([this](MicSetup& to) { to.stand(mic_).flipped = flipped_.getToggleState(); });
  };
  rows_[static_cast<std::size_t>(Page::sound)] = {&kind_, &pattern_, &level_.row, &pan_.row, &trim_.row,
                                                  &on_,   &mute_,    &solo_,      &flipped_};
}

/// The outputs are the shown microphone's, and its partner's if they are linked; the last two rows are for
/// all four.
void MicColumn::make_outputs() {
  std::vector<juce::Component*>& rows = rows_[static_cast<std::size_t>(Page::outputs)];
  for (std::size_t o = 0; o < to_.size(); ++o) {
    to_[o].setTooltip(o == 0 ? "To the main output: the mix, with its level and pan"
                             : "To an output of its own: before level, pan, mute and solo");
    to_[o].onClick = [this, o] {
      change_pair([this, o](MicStand& s) { s.to[o] = to_[o].getToggleState(); });
    };
    rows.push_back(&to_[o]);
  }
  for (std::size_t t = 0; t < kDelays.size(); ++t) travel_.addItem(kDelays[t], static_cast<int>(t) + 1);
  travel_.setTooltip(
      "Sound takes 2.9 ms for every meter. Count it from the nearest microphone, which is then heard at "
      "once; or in full, as in the room; or not at all. For all four");
  travel_.onChange = [this] {
    change([this](MicSetup& to) {
      to.rig.travel = static_cast<engine::MicTravel>(travel_.getSelectedItemIndex());
    });
  };
  even_.setTooltip(
      "On: as loud wherever a microphone stands as from a meter away, so that only the tone changes. Off: "
      "loud near the piano and soft far away, as in the room. For all four");
  even_.onClick = [this] {
    change([this](MicSetup& to) {
      for (MicStand& s : to.rig.stand) s.at.even = even_.getToggleState();
    });
  };
  rows.push_back(&travel_), rows.push_back(&even_);
}

/// The host's parameters are called mic_a1_level_db and so on (piano_params.hpp). The old links go first, so
/// that no row ever has two.
void MicColumn::attach() {
  const std::string id = "mic_" + std::string(kMicNames[static_cast<std::size_t>(mic_)]) + "_";
  for (const auto& [shared, what] :
       {std::pair(&level_, "level_db"), std::pair(&pan_, "pan"), std::pair(&trim_, "trim_ms")}) {
    shared->link.reset();
    if (juce::RangedAudioParameter* const p = processor_.host_param(id + what); p != nullptr)
      shared->link = std::make_unique<SlideLink>(*p, shared->row);
    shared->row.repaint();
  }
  mute_link_.reset();
  if (juce::RangedAudioParameter* const p = processor_.host_param(id + "mute"); p != nullptr)
    mute_link_ = std::make_unique<juce::ButtonParameterAttachment>(*p, mute_);
}

// ===========================================================================================================
// What it shows
// ===========================================================================================================

/// The rows follow, without saying so to anybody.
void MicColumn::show(const MicSetup& setup) {
  now_.setup = setup;
  const MicStand& s = setup.stand(mic_);
  for (int m = 0; m < engine::MicRig::kMics; ++m) {
    mics_.fill(m, setup.stand(m).on);
    now_.turns[static_cast<std::size_t>(m)] = now_.angles_of(m).turn;
  }
  if (!goes_on_) from_ = now_;
  if (const int spot = spot_of(s.at, plan_); spot >= 0)
    spot_.setSelectedItemIndex(spot, kQuiet);
  else
    spot_.setSelectedId(0, kQuiet);
  const output::Vec3 is = measured(s.at.place, plan_);
  measures_[0].setValue(1000.0 * is.x, kQuiet);
  measures_[1].setValue(1000.0 * is.y, kQuiet);
  measures_[2].setValue(1000.0 * is.z, kQuiet);
  const Angles look = now_.angles_of(mic_);
  tilt_.setValue(look.tilt, kQuiet), turned_.setValue(look.turn, kQuiet);
  linked_.rename("linked with " + juce::String(kMicSigns[static_cast<std::size_t>(mic_ ^ 1)]));
  linked_.setToggleState(setup.is_linked(mic_), kQuiet);

  kind_.setSelectedItemIndex(static_cast<int>(s.at.kind), kQuiet);
  pattern_.setValue(pressure_of(s.at), kQuiet);
  pattern_.setEnabled(s.at.kind == MicKind::ideal);
  on_.setToggleState(s.on, kQuiet);
  solo_.setToggleState(s.solo, kQuiet);
  flipped_.setToggleState(s.flipped, kQuiet);

  for (std::size_t o = 0; o < to_.size(); ++o) to_[o].setToggleState(s.to[o], kQuiet);
  travel_.setSelectedItemIndex(static_cast<int>(setup.rig.travel), kQuiet);
  const auto& stands = setup.rig.stand;
  even_.setToggleState(std::all_of(stands.begin(), stands.end(), [](const auto& m) { return m.at.even; }),
                       kQuiet);
}

/// The window asks for it at every look. A menu tells of a hand's pick only a message later: if the rows were
/// all set again in between, the menu would say the old choice by then, and the pick would be lost.
void MicColumn::show_plan(const engine::PianoPlan& plan) {
  if (plan == plan_) return;
  plan_ = plan;
  lay_lines();
  show(now_.setup);
}

/// They reach as far as a microphone may go (within(), mic_place.hpp), and their ticks are at the usual
/// places.
void MicColumn::lay_lines() {
  constexpr double kFine = 250.0;
  constexpr double kBeyond = 1.0e3;  // meters, farther than any bound
  const output::Vec3 low = measured(within({-kBeyond, -kBeyond, -kBeyond}, plan_), plan_),
                     high = measured(within({kBeyond, kBeyond, kBeyond}, plan_), plan_);
  const std::array<double, 3> least{1000.0 * low.x, 1000.0 * low.y, 1000.0 * low.z};
  const std::array<double, 3> most{1000.0 * high.x, 1000.0 * high.y, 1000.0 * high.z};
  const engine::MicRig usual = engine::moved(engine::usual_rig(), engine::kSteinwayB, plan_);
  const output::Vec3 there = measured(usual.stand[static_cast<std::size_t>(mic_)].at.place, plan_);
  const std::array<double, 3> tick{1000.0 * there.x, 1000.0 * there.y, 1000.0 * there.z};
  const std::array<double, 3> middle{0.5 * (least[0] + most[0]), 0.5 * (least[1] + most[1]), 300.0};
  for (std::size_t i = 0; i < measures_.size(); ++i) {
    measures_[i].setNormalisableRange(lens(least[i], most[i], middle[i], kFine));
    measures_[i].setDoubleClickReturnValue(true, tick[i]);
  }
}

/// One that the host doesn't take keeps its switch: the project may be opened where it does.
void MicColumn::show_used(const Outputs& used) {
  for (std::size_t o = 0; o < to_.size(); ++o) {
    const juce::String which = "to " + to_juce(kMicOutputNames[o]);
    to_[o].rename(used[o] || o == 0 ? which : which + ", off in the host");
  }
}

/// The rows stay; what they are linked to, and what they say, is the other one's.
void MicColumn::choose(int mic) {
  if (mic == mic_) return;
  mic_ = mic;
  mics_.choose(mic);
  attach();
  lay_lines();
  show(now_.setup);
}

/// Rows that aren't seen keep their places and their values.
void MicColumn::turn_to(Page page) {
  page_ = page;
  pages_.choose(static_cast<int>(page));
  for (std::size_t p = 0; p < rows_.size(); ++p)
    for (juce::Component* const row : rows_[p]) {
      addChildComponent(row);
      row->setVisible(p == static_cast<std::size_t>(page));
    }
}

/// Every page begins under the two rows at the top.
void MicColumn::resized() {
  Column::resized();
  for (const std::vector<juce::Component*>& page : rows_)
    for (std::size_t i = 0; i < page.size(); ++i)
      page[i]->setBounds(0, (2 + static_cast<int>(i)) * kRowHigh, getWidth(), kRowHigh);
}

}  // namespace bdsm::plugin::piano
