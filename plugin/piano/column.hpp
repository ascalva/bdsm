#pragma once
// -- Plugin / Column: what can be set of a part, one row below the other ------------------------------------
// OBJECT:    Column, rows one below the other; HostSlide, HostMenu and HostFlag, rows that hold one of the
//            host's parameters, the first by a SlideLink; and the columns of four parts: StringColumn,
//            HammerColumn, DamperColumn and BoardColumn.
// INVARIANT: every row stands kRowHigh below the one before it; a row of the host's keeps nothing of its own:
//            it shows the parameter and changes it; of every change that a hand begins the host hears the
//            end; what has no say on the piano that is chosen is gray.
// ENFORCED:  test: test_plugin_window.cpp ("... every row on the same lines", "... the host's parameters",
//            "... a window that goes under a hand").
// SEE:       rows.hpp (the rows); mic_column.hpp, tuning_column.hpp (the other two parts); piano_params.hpp
//            (the parameters, and what they do); piano_editor.hpp (who shows which column).
//
// Only what can be heard has a row. The six entries of the parameter table that no piano obeys yet (the
// strings' tension and stiffness, the unisons, the strike's place, the board's material, the losses at the
// strings' segments) have none: a control that does nothing is a lie. Nor has the monitor of the side chain,
// which belongs to no part of a piano: the host shows it. What one can only know, such as the board's
// thickness, stands there as words.

#include <functional>
#include <memory>
#include <vector>

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include "bdsm/assemblies/piano_model.hpp"

#include "engine_processor.hpp"
#include "partial_stems.hpp"
#include "rows.hpp"

namespace bdsm::plugin::piano {

/// Rows one below the other. For the message thread.
class Column : public juce::Component {
 public:
  static constexpr int kWidth = 312;  ///< as wide as it should be [px]
  static constexpr int kRows = 11;    ///< so many rows have room

  /// Everything where it belongs.
  void resized() override;

 protected:
  /// `row` comes under all others, and is as high as so many rows. It must live as long as the column.
  void add(juce::Component& row, int rows = 1);

 private:
  /// One of them.
  struct Place {
    juce::Component* row;  ///< who
    int rows;              ///< and how high
  };
  std::vector<Place> places_;  ///< from the top down
};

/// What joins a row to one of the host's parameters. A host plays no automation of a parameter while a hand
/// has it, from the hand's beginning to its end; and JUCE's attachment alone never says the end if the window
/// goes in between. This one does.
class SlideLink {
 public:
  /// Joined. Both must outlive it.
  SlideLink(juce::RangedAudioParameter& parameter, SlideRow& row)
      : parameter_(parameter), row_(row), link_(parameter, row) {}
  /// Parted, and if a hand still has the row, the host hears that it is over.
  ~SlideLink() {
    if (row_.held()) parameter_.endChangeGesture();
  }
  SlideLink(const SlideLink&) = delete;
  SlideLink& operator=(const SlideLink&) = delete;

 private:
  juce::RangedAudioParameter& parameter_;  ///< the host's
  SlideRow& row_;                          ///< who knows whether a hand has it
  juce::SliderParameterAttachment link_;   ///< JUCE's
};

/// A number that the host has.
struct HostSlide {
  /// The parameter `id` as this row, with this tip. As SlideRow has it: `digits` after the point of the
  /// number that one reads, which is the value times `times`.
  HostSlide(EngineProcessor& processor, const char* id, RowName name, const char* unit, int digits,
            const char* tip, double times = 1.0);
  SlideRow row;                     ///< the row
  std::unique_ptr<SlideLink> link;  ///< to the host; goes first
};
/// One of several that the host has.
struct HostMenu {
  /// Likewise. The host's names for the choices are the menu's.
  HostMenu(EngineProcessor& processor, const char* id, RowName name, const char* tip);
  MenuRow row;                                              ///< the row
  std::unique_ptr<juce::ComboBoxParameterAttachment> link;  ///< to the host; goes first
};
/// A switch that the host has.
struct HostFlag {
  /// Likewise.
  HostFlag(EngineProcessor& processor, const char* id, RowName name, const char* tip);
  FlagRow row;                                            ///< the row
  std::unique_ptr<juce::ButtonParameterAttachment> link;  ///< to the host; goes first
};

/// The strings: the metal in the bass, and one key's partials.
class StringColumn final : public Column {
 public:
  /// For this processor.
  explicit StringColumn(EngineProcessor& processor);
  /// The strings are this piano's.
  void use(PianoModel model);
  /// Whether the metal has a say.
  void allow_metal(bool may) { metal_.row.setEnabled(may); }
  /// One key's partials.
  [[nodiscard]] PartialStems& stems() noexcept { return stems_; }

 private:
  HostFlag metal_;      ///< on the full board only
  WordRow longest_;     ///< the longest string
  WordRow pull_;        ///< what all of them pull with
  PartialStems stems_;  ///< stems()
};

/// The hammers: from a key's velocity to their speed, the soft pedal, the knocks of the case.
class HammerColumn final : public Column {
 public:
  /// For this processor.
  explicit HammerColumn(EngineProcessor& processor);

 private:
  HostSlide softest_, hardest_, curve_, felt_, knocks_;  ///< from the top down
};

/// The dampers and their pedal.
class DamperColumn final : public Column {
 public:
  /// For this processor. `pedal(down)`: a hand has the sustain pedal so far down, 0 to 1.
  DamperColumn(EngineProcessor& processor, std::function<void(float)> pedal);
  /// The pedal is there now, whoever has moved it. For every look of the window's: as long as a hand has the
  /// row it changes nothing.
  void show_pedal(float down);

 private:
  SlideRow pedal_;                                         ///< the pedal itself: no parameter
  HostSlide strength_, bite_, width_, fastest_, slowest_;  ///< the host's, from the top down
  HostMenu sostenuto_;                                     ///< how the middle pedal works
};

/// The soundboard: which one, and what it is made of.
class BoardColumn final : public Column {
 public:
  /// For this processor.
  explicit BoardColumn(EngineProcessor& processor);
  /// It is this piano's.
  void use(PianoModel model);
  /// The board that the project asks for, in the parameter's order.
  [[nodiscard]] int chosen() const { return board_.row.getSelectedItemIndex(); }

 private:
  /// What the words say of the board that is chosen.
  void describe();

  HostMenu board_;                            ///< which one
  HostSlide high_;                            ///< the simplified board's high part
  WordRow made_of_, thickness_, ribs_;        ///< what there is to know of the computed one
  PianoModel model_ = PianoModel::grand_211;  ///< use()'s
};

}  // namespace bdsm::plugin::piano
