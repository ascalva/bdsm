#pragma once
// -- Plugin / Canvas: a picture in one ink ------------------------------------------------------------------
// OBJECT:    Canvas, a picture that knows no color, only how much ink lies on each of its pixels, with the
//            lines, shapes and discs that the window's figures are made of; Spot, a place on it; Stroke, how
//            a line is drawn; and Horizon, what a line behind other lines is hidden by.
// INVARIANT: what is drawn beyond the edge is left out and touches nothing; a line has the same strength in
//            every direction and at its corners, and the ink on it is its length times its width; a shape has
//            the ink of its area; the same calls make the same picture on every machine.
// ENFORCED:  test: test_plugin_figures.cpp ("canvas: ...").
// SEE:       figures.hpp and piano_figure.hpp (who draws on it); stage.cpp (who gives it a color).
//
// Why the window draws by itself. A figure has some thousand short lines, anew in every picture, thirty times
// a second, beside a piano that wants most of the machine. JUCE hands lines to the system's own drawing,
// which is made for a few large shapes and looks a little different on each system. Here a line costs what
// its pixels cost, and a test can read them.
//
// Ink. A pixel holds a number from 0, the ground, to 255, the full ink. Whoever shows the picture makes grays
// of them (look.hpp), so a figure is the same drawing in both looks.
//
// Lines. A pixel within half the line's width of its middle is full, one that lies a pixel farther out is
// empty, and between the two it is full in part: that is what makes a slanting line smooth. A line of many
// pieces would be twice as strong where two of them meet. So the pieces go into a second picture first, where
// each pixel keeps the most that any piece gives it, and what has come together there is then laid over the
// first picture in one go. The list of the pixels touched makes both cost no more than the line itself.
//
// Shapes. Each edge of a shape adds to each row it crosses how much of a pixel lies at its right, exactly;
// summed up along the row from the left, that is how much of every pixel lies within the shape. Edges that
// two shapes share cancel, so many shapes filled together are one without a seam.
//
// What hides what. The board's lines, the strings and the dampers' waves lie one behind the other, and each
// hides what lies behind it. One could draw them from the farthest on and wipe out the ground under each new
// one, which means filling fifty large shapes for each picture. Drawn from the nearest on there is nothing to
// wipe out. A Horizon keeps for each column of pixels how high the lines so far have come, and of a line
// behind them only what stands higher is drawn.

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace bdsm::plugin::piano {

/// A place on the picture, from its upper left corner [pt].
struct Spot {
  float x = 0.0F;  ///< to the right
  float y = 0.0F;  ///< down
};

/// How a line is drawn.
struct Stroke {
  float tone = 1.0F;  ///< how much ink: 0 the ground, 1 all of it
  float wide = 1.0F;  ///< its width [pt]
};

/// How high the lines in front have come, in every column of pixels (the overview).
class Horizon {
 public:
  /// Nothing is in front, in a picture of so many columns with `scale` pixels to the point.
  void begin(int columns, float scale);
  /// This line is, from now on: what lies lower than `above` over it is hidden [pt].
  void raise(std::span<const Spot> line, float above);
  /// How much of the pixel in column x whose upper edge is y can be seen: 0 to 1.
  [[nodiscard]] float seen(int x, int y) const noexcept;

 private:
  std::vector<float> top_;  ///< for each column [px]
  float scale_ = 1.0F;      ///< begin()'s
};

/// The picture (the overview). Any thread, one at a time. It allocates when it gets larger, and otherwise
/// only until its lists have their size.
class Canvas {
 public:
  /// An empty one, so many points large, with `scale` pixels to the point.
  void begin(float width, float height, float scale);
  /// Its pixels in a row,
  [[nodiscard]] int width() const noexcept { return width_; }
  /// its rows,
  [[nodiscard]] int height() const noexcept { return height_; }
  /// and how many to the point.
  [[nodiscard]] float scale() const noexcept { return scale_; }
  /// A row's ink, 0 to 255 for each pixel.
  [[nodiscard]] std::span<const std::uint8_t> row(int y) const noexcept;

  /// A line through these places, back to the first if it is `closed`; behind a horizon, if there is one.
  void line(std::span<const Spot> through, Stroke how, bool closed = false, const Horizon* front = nullptr);
  /// The parts of a line at which inside(place) is true.
  template <class Inside>
  void line_where(std::span<const Spot> through, Stroke how, Inside&& inside);
  /// The same as light: soft, `reach` to either side [pt], and added to what is there.
  void glow(std::span<const Spot> through, float tone, float reach, bool closed = false);
  /// A circle's line.
  void circle(Spot middle, float radius, Stroke how);
  /// A full disc.
  void disc(Spot middle, float radius, float tone);
  /// A full box.
  void box(Spot corner, float wide, float high, float tone);

  /// One more part of a shape, by its corners. Whichever way round they come,
  void shape(std::span<const Spot> corners);
  /// all parts since the last fill() are filled as one.
  void fill(float tone);

  /// Nothing is left where the shapes on `there` have their full ink, and less at their edges.
  void cut(const Canvas& there);
  /// The ink of `light` is added to what lies within the shapes on `there`. `light` is of the same size with
  /// half as many pixels to the point: as soft as glow() is nobody sees that, and it costs a quarter.
  void add(const Canvas& light, const Canvas& there);

 private:
  /// The pieces of a line go into cover_: at a distance d [px] from the middle by profile(d), nothing from
  /// `reach` on.
  template <class Profile>
  void trace(std::span<const Spot> through, bool closed, float reach, const Horizon* front,
             Profile&& profile);
  /// One edge of a shape goes into edges_ [px], `way` 1 or -1.
  void edge(float ax, float ay, float bx, float by, float way);
  /// All pixels from one corner up to the other, that one left out: empty if there are none.
  struct Box {
    int left = 0, top = 0, right = 0, foot = 0;  ///< [px]
  };

  int width_ = 0;                        ///< width()
  int height_ = 0;                       ///< height()
  float scale_ = 1.0F;                   ///< scale()
  std::vector<Spot> round_;              ///< a circle's corners, or a part of a line
  std::vector<std::uint8_t> ink_;        ///< row()
  std::vector<std::uint8_t> cover_;      ///< the line that is being drawn: how much of each pixel
  std::vector<std::uint32_t> touched_;   ///< the pixels of cover_ that are not empty
  std::vector<float> edges_;             ///< a shape's edges, two numbers more than pixels in each row
  std::vector<int> first_;               ///< in each row the first number of edges_ in use
  std::vector<int> last_;                ///< and the last one; before the first: none
  Box shapes_;                           ///< where fill() has been since begin()
  std::vector<std::uint16_t> two_rows_;  ///< of a light: what lies between two of its rows
};

/// Where a piece goes in or out it is cut, by halving, to a thousandth of its length.
template <class Inside>
void Canvas::line_where(std::span<const Spot> through, Stroke how, Inside&& inside) {
  round_.clear();
  const auto done = [&] {
    if (round_.size() > 1) line(round_, how);
    round_.clear();
  };
  for (std::size_t i = 0; i < through.size(); ++i) {
    const bool in = inside(through[i]);
    if (i > 0 && in != inside(through[i - 1])) {
      Spot a = through[i - 1], b = through[i];
      for (int half = 0; half < 10; ++half) {
        const Spot m{0.5F * (a.x + b.x), 0.5F * (a.y + b.y)};
        (inside(m) == in ? b : a) = m;
      }
      round_.push_back(b);
      if (!in) done();
    }
    if (in) round_.push_back(through[i]);
  }
  done();
}

}  // namespace bdsm::plugin::piano
