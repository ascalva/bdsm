#pragma once
// -- Plugin / MicColumn: what can be set of a microphone ----------------------------------------------------
// OBJECT:    MicColumn, the controls of the microphones: which of the four is shown, and on three pages where
//            that one stands, what it is and how loud, and where it goes.
// INVARIANT: a hand's change goes out as one whole setup, and only show() decides what the rows say, so they
//            never disagree with the picture; what two microphones do together as a pair both of them get
//            while they are linked, and what is each one's own only the one that is shown.
// ENFORCED:  test: test_plugin_window.cpp ("... a microphone's rows", "... a hand on a row that comes back",
//            "... a pick that a look comes after", "... a typed number", "... where the microphones go").
// SEE:       mic_setup.hpp (the setup); mic_place.hpp (the three measures); pattern.hpp (the patterns'
//            names); stage.hpp (the same microphones in the picture); piano_params.hpp (level, pan, trim and
//            mute, which are the host's); ADR-0007 6.
//
//   (o) AL   (o) AR   [ ] BL   [ ] BR       which one; its mark is full while it is on
//   place    sound    outputs               which page
//
//   place     a listed place; x, y and z; how far it is tilted from
//             looking straight down, and which way it is turned then; linked   both of a pair
//   sound     the kind, and the ideal kind's pattern                           both of a pair
//             level, left-right, later by, muted (the host's); on, solo,
//             upside down                                                      its own
//   outputs   the five that it may go to                                       both of a pair
//             how the travel times count; as loud anywhere                     all four
//
// Listed places. The left one of a pair goes to the left place, the right one to the right one, and one whose
// partner is neither linked nor on to the one in the middle.
//
// Angles. A microphone's aim is a direction, which has two angles: the tilt from straight down to the board,
// 0 to 180 degrees, and the turn around the vertical, from the tail (0) toward the treble side (90). One that
// looks straight down or up has no turn. The column then keeps the last one, so that a hand that goes on
// tilting comes out where it went in. A linked partner tilts and turns by as much.
//
// Pairs. A wall, the lid or the end of a row may stop one of two that are linked and not the other. So as
// long as a hand has a row, its whole way counts from how both were when it came, and not from step to step:
// a hand that comes back has changed nothing.
//
// Distances. A microphone may be five meters away, and the difference between two good places is a hand's
// width. So the lines of x, y and z are like a map seen through a lens: fine near the piano, and the coarser
// the farther away.

#include <array>
#include <functional>
#include <memory>

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include "bdsm/engine/mic_rig.hpp"

#include "column.hpp"
#include "mic_place.hpp"
#include "mic_setup.hpp"
#include "rows.hpp"

namespace bdsm::plugin::piano {

/// The microphones' controls (the overview). For the message thread.
class MicColumn final : public Column {
 public:
  /// What stands under the two rows at the top.
  enum class Page : std::uint8_t { place, sound, outputs };
  static constexpr int kPages = 3;  ///< how many there are
  /// Which outputs the host takes.
  using Outputs = std::array<bool, engine::kMicOutputs>;
  /// Where a hand's doing goes. None may be empty.
  struct Hands {
    std::function<void(const MicSetup&)> give;  ///< the microphones are to be these
    std::function<void(int)> choose;            ///< this one is to be shown
    Allowed allowed;                            ///< the nearest place where one may stand
  };

  /// The usual microphones, the first one shown, on the first page.
  MicColumn(EngineProcessor& processor, Hands hands);

  /// This setup is everybody's now.
  void show(const MicSetup& setup);
  /// The listed places, and the measures, are this piano's. Nothing happens if they are already.
  void show_plan(const engine::PianoPlan& plan);
  /// The host takes these outputs.
  void show_used(const Outputs& used);
  /// This microphone is the one that is shown.
  void choose(int mic);
  /// The one that is.
  [[nodiscard]] int mic() const noexcept { return mic_; }
  /// This page.
  void turn_to(Page page);

  void resized() override;  ///< the rows of every page, below the two at the top

 private:
  /// A row for a number of the host's that is another one for each microphone.
  struct Shared {
    SlideRow row;                     ///< the row
    std::unique_ptr<SlideLink> link;  ///< to the shown microphone's; goes first
  };
  /// How a microphone looks: its two angles [degrees].
  struct Angles {
    double tilt = 0.0;  ///< from straight down
    double turn = 0.0;  ///< from the tail toward the treble side
  };
  /// The microphones at one moment.
  struct State {
    MicSetup setup;                                     ///< all that they are,
    std::array<double, engine::MicRig::kMics> turns{};  ///< and the last turn that each had [degrees]
    /// How microphone `mic` looks; one that has no turn has the last one.
    [[nodiscard]] Angles angles_of(int mic) const;
  };
  /// What the hand has made of the last setup: f(setup) on a copy, given if it is another one, and shown.
  template <class F>
  void change(F&& f);
  /// The shown microphone, or both of its pair if they are linked: f(stand).
  template <class F>
  void change_pair(F&& f);
  /// To a listed place.
  void go_to(engine::MicSpot spot);
  /// A hand has set measure `i`: 0 for x, 1 for y, 2 for z.
  void move(std::size_t i);
  /// Or one of the two angles.
  void aim();

  void make_place();    ///< the first page's rows, and who hears them
  void make_sound();    ///< the second's
  void make_outputs();  ///< the third's
  /// The rows for level, pan, trim and mute are the shown microphone's.
  void attach();
  /// The lines of x, y and z, with their ticks, are the shown microphone's at this piano.
  void lay_lines();

  EngineProcessor& processor_;                   ///< who has the host's parameters
  Hands hands_;                                  ///< the constructor's
  State now_;                                    ///< show()'s
  State from_;                                   ///< the same, or as it was when a hand took a row
  bool goes_on_ = false;                         ///< what show() gets comes from a hand that has one
  engine::PianoPlan plan_ = engine::kSteinwayB;  ///< show_plan()'s
  int mic_ = 0;                                  ///< mic()
  Page page_ = Page::place;                      ///< turn_to()'s

  PickRow mics_, pages_;                                        ///< the two rows at the top
  MenuRow spot_;                                                ///< place: a listed one
  std::array<SlideRow, 3> measures_;                            ///< x, y, z [mm]
  SlideRow tilt_, turned_;                                      ///< the two angles
  FlagRow linked_;                                              ///< with its partner
  MenuRow kind_;                                                ///< sound: what it is
  SlideRow pattern_;                                            ///< and an ideal one's pattern
  Shared level_, pan_, trim_;                                   ///< the host's
  FlagRow on_, mute_, solo_, flipped_;                          ///< switches
  std::unique_ptr<juce::ButtonParameterAttachment> mute_link_;  ///< the host's, too
  std::array<FlagRow, engine::kMicOutputs> to_;                 ///< outputs: which ones
  MenuRow travel_;                                              ///< how the travel times count
  FlagRow even_;                                                ///< as loud anywhere
  std::array<std::vector<juce::Component*>, kPages> rows_;      ///< each page's, from the top down
};

}  // namespace bdsm::plugin::piano
