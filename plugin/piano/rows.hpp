#pragma once
// -- Plugin / Rows: the window's controls, all on the same lines --------------------------------------------
// OBJECT:    SlideRow, MenuRow, FlagRow, WordRow, TextRow, FileRow and PickRow, one control each; kRowHigh
//            and its fellows, the measures that all of them share; line_of(), where a slider's line lies.
// INVARIANT: every row is kRowHigh high; its name begins at kRowName and stands on kRowBase, its value ends
//            at the right edge and stands on the same line; a line to slide along lies at kRowLine. A row
//            draws nothing of its own that is not at one of these places. What somebody types is the value,
//            or the end of the row's range that is nearest to it; what cannot be read changes nothing. No
//            row takes the keyboard but the field that a number is typed into.
// ENFORCED:  test: test_plugin_window.cpp ("... every row on the same lines", which finds the ink in a
//            picture of each; "... a typed number", "... a click on a row", "... the keyboard is not the
//            window's").
// SEE:       column.hpp (rows one below the other); look.hpp (the inks and letters, menus and tips).
//
//   0   28                                     width
//   |   |                                          |
//   v1  softest                            0.50 m/s     25   what the words stand on
//       ----------|--------[]-----------------------    39.5 the line: a tick at the usual value, a handle
//                                                       48   the next row
//
// A row is a sign, which stands for the quantity in a formula, a name and a value with its unit. It has no
// frame. The line is bright from the usual value to the one that is set, so one sees at a glance what has
// been changed.
//
// Sliding. On the line the handle jumps to the pointer; higher up, on the words, it goes along with it from
// where it is, a quarter as far, for small changes. A double click brings the usual value back, or on the
// value itself opens a field to type one. What lies above kWordsFoot belongs to the words, for both: else the
// first click of the two would already have moved the value.
//
// The keyboard. JUCE's menus and buttons ask for it, and a click anywhere in a window gives it to the first
// one that does. A menu that has it steps on with the arrow keys: whoever has just played a string would have
// exchanged the piano with the next one. So these give it up, and the keys stay the host's.

#include <functional>
#include <memory>
#include <optional>
#include <vector>

#include <juce_gui_basics/juce_gui_basics.h>

#include "look.hpp"
#include "signs.hpp"

namespace bdsm::plugin::piano {

inline constexpr int kRowHigh = 48;       ///< from one row to the next [px]
inline constexpr float kRowName = 28.0F;  ///< where the names begin [px]
inline constexpr float kRowBase = 25.0F;  ///< what the words stand on [px]
inline constexpr float kRowLine = 39.5F;  ///< where the line lies [px]
/// Above this a click is one on the words, below it one on the line [px].
inline constexpr float kWordsFoot = kRowBase + 6.0F;

/// Where the middle of this slider's handle can be: from the least value to the greatest.
[[nodiscard]] juce::Line<float> line_of(const juce::Component& slider);

/// The sign and the name of a row, and the parts of drawing that all rows have in common.
struct RowName {
  juce::String sign;  ///< what stands for it in a formula, or nothing
  juce::String name;  ///< what it is

  /// Both at their places.
  void draw(juce::Graphics& g, const juce::Component& on) const;
  /// `value` in the ink of values, and after it `unit` in a softer one, up to `right`. How wide that is.
  static float draw_value(juce::Graphics& g, const juce::Component& on, const juce::String& value,
                          const juce::String& unit, float right);
  /// The line under a row that has nothing to slide.
  static void draw_foot(juce::Graphics& g, const juce::Component& on);
};

/// A number on a line (the overview).
class SlideRow final : public juce::Slider {
 public:
  /// What makes a value a text without its unit.
  using Words = std::function<juce::String(double)>;
  /// And what makes a text that somebody has typed a value again; nothing if it is none.
  using Reader = std::function<std::optional<double>(const juce::String&)>;

  /// This one, with so many digits after the point. `times`: the number that one reads is the value times it.
  SlideRow(RowName name, juce::String unit, int digits, double times = 1.0);
  /// These words for the values instead of numbers, and who understands them.
  void say(Words words, Reader reader) {
    words_ = std::move(words), reader_ = std::move(reader);
    repaint();
  }
  /// Who reads what somebody types: for a row whose numbers may come in several units.
  void read_by(Reader reader) { reader_ = std::move(reader); }
  /// From `least` to `most`, and the usual one, which a double click brings back.
  void range(double least, double most, double usual);
  /// The value as one reads it, without its unit.
  [[nodiscard]] juce::String text() const;
  /// What it is a name for.
  [[nodiscard]] const juce::String& name() const noexcept { return name_.name; }
  /// The field for a typed number opens.
  void open_field();
  /// Somebody has typed this: the value from now on, if it is one. "440,5" and "440.5 Hz" are, for a row that
  /// counts in Hz; "0.44 kHz" is none.
  bool type(const juce::String& text);
  /// Whether a hand has it: a change has begun and isn't over.
  [[nodiscard]] bool held() const noexcept { return held_; }

  void paint(juce::Graphics& g) override;                     ///< the overview's picture
  void mouseDown(const juce::MouseEvent& e) override;         ///< on the line, or on the words
  void mouseDoubleClick(const juce::MouseEvent& e) override;  ///< the usual value, or a field to type one
  void startedDragging() override { held_ = true; }           ///< for held()
  void stoppedDragging() override { held_ = false; }          ///< likewise

 private:
  RowName name_;        ///< who it is
  juce::String unit_;   ///< and in what one counts it
  int digits_ = 0;      ///< after the point
  double times_ = 1.0;  ///< from a value to the number that one reads
  /// The number in a text, with this row's unit behind it or none.
  [[nodiscard]] std::optional<double> number_in(const juce::String& text) const;

  Words words_;                              ///< say()
  Reader reader_;                            ///< say() or read_by(); empty: number_in()
  bool held_ = false;                        ///< held()
  std::unique_ptr<juce::TextEditor> field_;  ///< open_field(), while it is open
};

/// One of several.
class MenuRow final : public juce::ComboBox {
 public:
  /// This one. Without a name it is only the choice, from the left: a menu for the top line.
  explicit MenuRow(RowName name);
  /// What it says: the choice, or its words for none.
  [[nodiscard]] juce::String shown() const;
  /// Its name, shown() and a small arrow.
  void paint(juce::Graphics& g) override;
  /// JUCE's frame is not drawn, so nothing else is to do.
  void paintOverChildren(juce::Graphics&) override {}

 private:
  RowName name_;  ///< who it is
};

/// On or off.
class FlagRow final : public juce::ToggleButton {
 public:
  /// This one.
  explicit FlagRow(RowName name);
  /// It is called so from now on.
  void rename(const juce::String& name);
  /// Its name, a circle, and whether it is on.
  void paintButton(juce::Graphics& g, bool over, bool down) override;

 private:
  RowName name_;  ///< who it is
};

/// Something that one can only read.
class WordRow final : public juce::Component, public juce::SettableTooltipClient {
 public:
  /// This one.
  explicit WordRow(RowName name) : name_(std::move(name)) {}
  /// What it says, with its unit.
  void say(const juce::String& value, const juce::String& unit = {});
  /// The value that it says.
  [[nodiscard]] const juce::String& value() const noexcept { return value_; }
  /// Its name and its value.
  void paint(juce::Graphics& g) override;

 private:
  RowName name_;        ///< who it is
  juce::String value_;  ///< say()'s
  juce::String unit_;   ///< likewise
};

/// A sentence or two, in lines as long as there is room, from where the names begin.
class TextRow final : public juce::Component {
 public:
  /// This.
  void say(const juce::String& text);
  /// What it says.
  [[nodiscard]] const juce::String& text() const noexcept { return text_; }
  /// The sentences.
  void paint(juce::Graphics& g) override;

 private:
  juce::String text_;  ///< say()'s
};

/// A file that somebody can choose, and give up again.
class FileRow final : public juce::Button {
 public:
  /// This one; `none` is what it says without a file.
  FileRow(RowName name, juce::String none);
  /// This file's name, or none.
  void show(const juce::String& file);
  /// The button that gives it up.
  [[nodiscard]] juce::Button& remover() noexcept { return *remove_; }
  void paintButton(juce::Graphics& g, bool over, bool down) override;  ///< its name and the file's
  void resized() override;                                             ///< the cross at the right edge

 private:
  RowName name_;                          ///< who it is
  juce::String none_;                     ///< the constructor's
  juce::String file_;                     ///< show()'s
  std::unique_ptr<juce::Button> remove_;  ///< remover()
};

/// A few words of which one is chosen, each with a mark before it if it has one.
class PickRow final : public juce::Component {
 public:
  /// The mark before a word: full if what the word stands for is on.
  enum class Mark : std::uint8_t { none, disc, square };
  /// One of them.
  struct Item {
    juce::String word;       ///< what it is called
    Mark mark = Mark::none;  ///< its mark
    juce::String tip;        ///< and its tip
  };

  /// These, the first one chosen.
  explicit PickRow(const std::vector<Item>& items);
  /// The words go with it.
  ~PickRow() override;
  /// Somebody has chosen this one.
  std::function<void(int)> on_pick;
  /// That one is.
  void choose(int i);
  /// The one that is.
  [[nodiscard]] int chosen() const noexcept { return chosen_; }
  /// Whether this one's mark is full.
  void fill(int i, bool full);
  /// The words at even distances.
  void resized() override;

 private:
  class Word;                                 ///< one of them
  std::vector<std::unique_ptr<Word>> words_;  ///< all
  int chosen_ = 0;                            ///< chosen()
};

}  // namespace bdsm::plugin::piano
