// -- Plugin / Sheet: the frame, the title block and the lists -----------------------------------------------
// OBJECT:    the functions of sheet.hpp.
// INVARIANT: that header's.
// ENFORCED:  review: as sheet.hpp says.
// SEE:       sheet.hpp (what each is for).

#include "sheet.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <string>

namespace bdsm::plugin::piano {

namespace {

using Area = juce::Rectangle<float>;
using Point = juce::Point<float>;
using Where = juce::Justification;

/// A number with at most one decimal place: "9", "31.5".
juce::String short_number(double x) {
  const double tenth = std::round(10.0 * x) / 10.0;
  return tenth == std::round(tenth) ? juce::String(juce::roundToInt(tenth)) : juce::String(tenth, 1);
}
/// "31.5 x 38 mm", with the sign that belongs there.
juce::String two_sizes(double a, double b) {
  return short_number(a) + juce::String::fromUTF8(" \xc3\x97 ") + short_number(b) + " mm";
}

/// How many strings all keys have together.
int strings_of(const PianoDrawing& piano) {
  int all = 0;
  for (const DrawnString& s : piano.strings) all += s.count;
  return all;
}

}  // namespace

/// Eight zones along, five down.
void paint_frame(const Pen& pen, Area all) {
  const Area inner = all.reduced(kStrip);
  const juce::Colour thin = pen[Ink::mid], words = pen[Ink::soft];
  pen.graphics().setColour(thin);
  pen.graphics().drawRect(all, Pen::kThin);
  constexpr int kAlong = 8, kDown = 5;
  for (int i = 0; i < kAlong; ++i) {
    const float wide = inner.getWidth() / kAlong, x = inner.getX() + wide * static_cast<float>(i);
    for (const float y : {all.getY(), inner.getBottom()}) {
      if (i > 0) pen.line({x, y}, {x, y + kStrip}, thin);
      pen.words(juce::String(i + 1), {x, y, wide, kStrip}, Where::centred, words);
    }
  }
  for (int i = 0; i < kDown; ++i) {
    const float high = inner.getHeight() / kDown, y = inner.getY() + high * static_cast<float>(i);
    for (const float x : {all.getX(), inner.getRight()}) {
      if (i > 0) pen.line({x, y}, {x + kStrip, y}, thin);
      pen.words(juce::String::charToString(static_cast<juce::juce_wchar>('A' + i)), {x, y, kStrip, high},
                Where::centred, words);
    }
  }
  pen.graphics().setColour(pen[Ink::line]);
  pen.graphics().drawRect(inner, Pen::kThick);
}

/// Three rows: the piano, the program, and four small fields.
void paint_title(const Pen& pen, Area in, const PianoLines& piano, const juce::String& what, int sheet,
                 int sheets) {
  const juce::Colour edge = pen[Ink::line], text = pen[Ink::text], soft = pen[Ink::soft];
  pen.graphics().setColour(edge);
  pen.graphics().drawRect(in, Pen::kMiddle + 0.4F);
  Area first = in.removeFromTop(50.0F), second = in.removeFromTop(27.0F);
  for (const float y : {second.getY(), in.getY()}) pen.line({in.getX(), y}, {in.getRight(), y}, edge);

  juce::String name = "GRAND PIANO";
  if (piano.drawing() != nullptr) name << ", " << juce::String(0.001 * piano.drawing()->long_mm, 2) << " m";
  first = first.reduced(10.0F, 4.0F);
  pen.words(name, first.removeFromTop(24.0F), Where::centredLeft, text, 19.0F, Weight::bold);
  pen.words(what, first, Where::centredLeft, soft, 12.5F);
  second = second.reduced(10.0F, 0.0F);
  pen.words("Bounded Dissipative Solver and Modeler", second, Where::centredLeft, text, 13.0F,
            Weight::medium);
  pen.words("BDSM", second, Where::centredRight, text, 14.0F, Weight::bold);

  const float wide = in.getWidth() / 4.0F;
  const std::array<juce::String, 4> captions{"measures", "projection", "sheet", "version"};
  const std::array<juce::String, 4> values{"mm", "", juce::String(sheet) + " of " + juce::String(sheets),
                                           JucePlugin_VersionString};
  for (std::size_t i = 0; i < captions.size(); ++i) {
    Area field = in.withX(in.getX() + wide * static_cast<float>(i)).withWidth(wide);
    if (i > 0) pen.line(field.getTopLeft(), field.getBottomLeft(), edge);
    field = field.reduced(10.0F, 3.0F);
    pen.words(captions[i], field.removeFromTop(14.0F), Where::centredLeft, soft);
    pen.words(values[i], field, Where::centredLeft, text, 13.0F, Weight::medium);
    if (i != 1) continue;
    // First-angle projection: a cone from its side, and to the right of it as one sees it from the left.
    const Point middle(field.getX() + 9.0F, field.getCentreY());
    juce::Path cone;
    cone.addQuadrilateral(middle.x - 9.0F, middle.y - 2.5F, middle.x + 9.0F, middle.y - 5.0F, middle.x + 9.0F,
                          middle.y + 5.0F, middle.x - 9.0F, middle.y + 2.5F);
    pen.stroke(cone, text, 1.0F);
    pen.graphics().setColour(text);
    for (const float r : {2.5F, 5.0F})
      pen.graphics().drawEllipse(Area(2.0F * r, 2.0F * r).withCentre(middle.translated(24.0F, 0.0F)), 1.0F);
    pen.dashed(middle.translated(-13.0F, 0.0F), middle.translated(33.0F, 0.0F), Dashes::center, soft, 0.6F);
  }
}

/// In the order in which their numbers stand beside the plan.
void paint_parts(const Pen& pen, Point corner, const PianoDrawing& piano) {
  struct Row {
    juce::String number, count, part, material, size;
  };
  const std::array<Row, 6> rows{
      {{"no.", "qty", "part", "material", "size"},
       {"1", "1", "bass bridge", "maple", two_sizes(piano.bridge_wide_mm, piano.bass_high_mm)},
       {"2", juce::String(piano.ribs.size()), "ribs", "spruce", short_number(piano.rib_high_mm) + " mm high"},
       {"3", "1", "soundboard", "spruce",
        short_number(piano.board_middle_mm) + " mm, " + short_number(piano.board_edge_mm) + " at the edge"},
       {"4", "1", "long bridge", "maple", two_sizes(piano.bridge_wide_mm, piano.treble_high_mm)},
       {"5", juce::String(strings_of(piano)), "strings", "steel, copper",
        "to " + juce::String(juce::roundToInt(piano.longest_mm)) + " mm, pull " +
            juce::String(juce::roundToInt(piano.pull_kn)) + " kN"}}};
  constexpr std::array<float, 6> kFrom{0.0F, 26.0F, 58.0F, 130.0F, 204.0F, kPartsWide};
  const Area all(corner.x, corner.y, kPartsWide, kPartsHigh);
  const float high = kPartsHigh / static_cast<float>(rows.size());
  for (std::size_t r = 0; r < rows.size(); ++r) {
    const float y = all.getY() + high * static_cast<float>(r);
    const bool head = r == 0;
    if (r > 0) pen.line({all.getX(), y}, {all.getRight(), y}, pen[head || r == 1 ? Ink::line : Ink::faint]);
    const std::array<const juce::String*, 5> cells{&rows[r].number, &rows[r].count, &rows[r].part,
                                                   &rows[r].material, &rows[r].size};
    for (std::size_t c = 0; c < cells.size(); ++c) {
      const Area cell(all.getX() + kFrom[c], y, kFrom[c + 1] - kFrom[c], high);
      pen.words(*cells[c], c < 2 ? cell : cell.withTrimmedLeft(5.0F),
                c < 2 ? Where::centred : Where::centredLeft, pen[head ? Ink::soft : Ink::text],
                head ? 11.0F : 12.0F);
    }
  }
  pen.graphics().setColour(pen[Ink::line]);
  pen.graphics().drawRect(all, Pen::kMiddle);
}

/// Each part's place is found by the strings, since they lead over both bridges: the strings of the fourth
/// key for the bass bridge, and so on. The board shows beyond the ends of its ribs; the place there is a
/// little farther from the bass side than the rib's that has the number above, on every piano, so that the
/// lines to the two numbers do not cross.
void paint_part_numbers(const Pen& pen, const Axes& axes, const PianoLines& piano, float floor) {
  const PianoDrawing* const it = piano.drawing();
  if (it == nullptr || it->strings.size() < 88 || it->ribs.size() < 3) return;
  const auto at = [&](double x_mm, double y_mm) {
    return axes.to_screen(Side::above, {0.001 * x_mm, 0.001 * y_mm, 0.0});
  };
  const DrawnString &low = it->strings[3], &long_one = it->strings[42], &high = it->strings[66];
  const auto end_of = [&](std::size_t rib) {
    const DrawnPoint(&corner)[4] = it->ribs[rib].corner;
    return juce::Point<double>(0.5 * (corner[2].x + corner[3].x), 0.5 * (corner[2].y + corner[3].y));
  };
  const juce::Point<double> rib = end_of(2), beyond = (end_of(1) + rib) * 0.5;
  const std::array<Point, 5> parts{
      at(low.bridge.x, low.bridge.y), at(rib.x - 14.0, rib.y - 14.0), at(beyond.x + 60.0, beyond.y + 60.0),
      at(long_one.bridge.x, long_one.bridge.y),
      at(0.5 * (high.agraffe.x + high.bridge.x), 0.5 * (high.agraffe.y + high.bridge.y))};
  const float x = axes.to_screen(Side::above, {piano.along().getEnd(), 0.0, 0.0}).x + 56.0F;
  constexpr float kApart = 22.0F, kBelow = 14.0F;  // from one number to the next, and under the last [px]
  float y = std::min(axes.to_screen(Side::above, {0.0, 0.30, 0.0}).y,
                     floor - kBelow - kApart * static_cast<float>(parts.size() - 1));
  for (std::size_t i = 0; i < parts.size(); ++i, y += kApart) {
    const Point middle(x, y);
    const Point way = (middle - parts[i]) / std::max(middle.getDistanceFrom(parts[i]), 1.0F);
    pen.line(parts[i], middle - way * 9.0F, pen[Ink::mid], 0.7F);
    pen.graphics().fillEllipse(Area(4.0F, 4.0F).withCentre(parts[i]));
    const Area circle = Area(18.0F, 18.0F).withCentre(middle);
    pen.graphics().setColour(pen[Ink::ground]);
    pen.graphics().fillEllipse(circle);
    pen.graphics().setColour(pen[Ink::line]);
    pen.graphics().drawEllipse(circle, 1.1F);
    pen.words(juce::String(static_cast<int>(i) + 1), circle, Where::centred, pen[Ink::text], 12.0F,
              Weight::medium);
  }
}

/// From the left: three kinds of lines; at the right the scale.
void paint_key(const Pen& pen, Area in, const Axes& axes) {
  const float y = in.getCentreY();
  float x = in.getX();
  const auto word = [&](const juce::String& text) {
    const float wide = Pen::width(text) + 4.0F;
    pen.words(text, {x + 5.0F, in.getY(), wide, in.getHeight()}, Where::centredLeft, pen[Ink::soft]);
    x += wide + 16.0F;
  };
  constexpr float kLong = 26.0F;
  pen.line({x, y}, {x + kLong, y}, pen[Ink::line], Pen::kThick), x += kLong, word("edge");
  pen.dashed({x, y}, {x + kLong, y}, Dashes::hidden, pen[Ink::mid]), x += kLong, word("hidden");
  pen.dashed({x, y}, {x + kLong + 6.0F, y}, Dashes::center, pen[Ink::mid]), x += kLong + 6.0F,
      word("hammers");

  const float half = 0.5F * axes.scale(), to = in.getRight() - 1.0F;
  pen.line({to - half, y + 5.0F}, {to, y + 5.0F}, pen[Ink::line], Pen::kMiddle);
  for (int i = 0; i <= 5; ++i) {
    const float mark = to - half * static_cast<float>(i) / 5.0F;
    pen.line({mark, y + 5.0F}, {mark, y + (i % 5 == 0 ? 0.0F : 2.0F)}, pen[Ink::line], Pen::kThin);
  }
  pen.words("500 mm", {to - half - 20.0F, y - 12.0F, half + 40.0F, 14.0F}, Where::centred, pen[Ink::soft]);
}

/// Each on its own line.
void paint_notes(const Pen& pen, Area in, std::span<const char* const> notes) {
  pen.words("NOTES", in.removeFromTop(18.0F), Where::centredLeft, pen[Ink::text], 13.0F, Weight::bold);
  int number = 0;
  for (const char* const note : notes) {
    const Area line = in.removeFromTop(16.0F);
    pen.words(juce::String(++number), line.withWidth(10.0F), Where::centredLeft, pen[Ink::soft], 12.0F);
    pen.words(juce::String::fromUTF8(note), line.withTrimmedLeft(16.0F), Where::centredLeft, pen[Ink::soft],
              12.0F);
  }
}

}  // namespace bdsm::plugin::piano
