#pragma once
// -- Plugin / TuningColumn: what can be set of the tuning ---------------------------------------------------
// OBJECT:    TuningColumn, the controls for a project's tuning: the pitch of its A4, a temperament and the
//            key that it is on, the stretch, a scale and a map of the keys from files of the player's own, a
//            single note moved by hand, and a line that says what comes of it.
// INVARIANT: it keeps nothing: what it shows is the processor's setup, asked for at every look(), and a hand
//            gives the processor a whole TuningSetup; what the strings cannot have changes nothing, the rows
//            go back to what is, and the line says why; a row that has no say, since a scale or a map has
//            taken its place, cannot be moved; a scale from a file is never written over by a hand.
// ENFORCED:  test: test_plugin_tuning.cpp ("... the column", "... a note moved by hand").
// SEE:       tuning_setup.hpp (what a project keeps, and who says what); piano_plugin.hpp (set_tuning, and
//            how long it takes); stage.hpp (the circle on which a hand moves a note); rows.hpp (the rows).
//
//   A        440.0 Hz                      the pitch of A4
//            as      440  today's standard  one that many have tuned to
//            temperament   Werckmeister III
//            its key                     C
//   S        stretch                 100 %
//            own scale       partch_43.scl  x
//            key map                  none
//            pull as far as it takes    on
//            The strings are being tuned. What rings goes on until they are
//
// One piano for one change. A row that is dragged would ask for another piano at every pixel, and each takes
// half a second or two to make. So the rows speak when they are let go.
//
// A scale that the strings refuse. An octave of nineteen steps lies far from the pitches that the strings
// were made for, and they refuse it at first. The column then remembers it: the switch "pull as far as it
// takes" asks for it once more, and nobody has to look for the file again.
//
// A note moved by hand. The circle shows where the twelve notes lie, stretch and all. When one is moved by so
// many cents, what the project gets is a scale of twelve notes, called "by hand": the notes as they lay
// without the stretch, which the piano adds by itself, and that one moved. It begins on the temperament's
// key. A4 keeps its pitch: whoever moves the A moves all others the other way. Where a file's scale or a map
// is in use no note can be moved, since the file's text would be lost.

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>

#include <juce_gui_basics/juce_gui_basics.h>

#include "column.hpp"
#include "rows.hpp"
#include "tuning_setup.hpp"

namespace bdsm::plugin::piano {

class GrandProcessor;

/// The controls of the tuning (the overview). For the message thread.
class TuningColumn final : public Column {
 public:
  /// The two kinds of file.
  enum class Kind : std::uint8_t {
    scale,   ///< .scl
    key_map  ///< .kbm
  };

  /// For the tuning of this processor, which outlives it.
  explicit TuningColumn(GrandProcessor& processor);

  /// Shows what has changed elsewhere: another setup (a project), or what there is to say. For the window's
  /// timer.
  void look();
  /// The player has chosen this file: it becomes the scale or the map, if the strings can have it.
  void open(Kind kind, const juce::File& file);
  /// A hand has moved a note, 0 for C, by so many cents from where the tuning has it.
  void move_note(int note, double cents);
  /// What its line says now.
  [[nodiscard]] const std::string& says() const noexcept { return says_; }

 private:
  /// The setup with f(setup) done to it, to the processor.
  template <class F>
  void change(F&& f);
  /// This one, whole.
  void give(const TuningSetup& setup);
  /// The rows follow, without a word to anybody.
  void show(const TuningSetup& setup);
  /// The system's window to choose a file in.
  void choose(Kind kind);
  /// The pitch, the temperament and the stretch.
  void make_reference();
  /// The files, and the switch that goes with them.
  void make_files();
  /// The row of a kind.
  [[nodiscard]] FileRow& row(Kind kind) noexcept { return kind == Kind::scale ? scale_ : key_map_; }

  GrandProcessor& processor_;           ///< whose tuning it is
  TuningSetup setup_;                   ///< as it is shown
  std::optional<TuningSetup> refused_;  ///< what the strings could not have last, until anything changes
  std::string why_not_;                 ///< and why
  std::string says_;                    ///< the line

  SlideRow a4_;                                 ///< A4's pitch
  MenuRow usual_, temperament_, tonic_;         ///< usual ones; the temperament, and its key
  SlideRow stretch_;                            ///< the stretch
  FileRow scale_, key_map_;                     ///< the player's own
  FlagRow keep_;                                ///< TuningSetup::keep_strings
  TextRow line_;                                ///< says(), as a sentence
  std::unique_ptr<juce::FileChooser> chooser_;  ///< while it is open
};

}  // namespace bdsm::plugin::piano
