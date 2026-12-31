// -- Tests / BDSM Piano's figures: the picture in one ink, and what is drawn on it --------------------------
// OBJECT:    the canvas (how much ink a line and a shape leave, and what hides what), the signs, the two
//            pianos' shapes, the strings' motion, the board's picture, and the six figures: which key, note,
//            microphone or material lies under a place of them.
// INVARIANT: no window, no processor and no display: a picture is an array of numbers, which the cases read.
// ENFORCED:  test (these cases).
// SEE:       plugin/piano/canvas.hpp, signs.hpp, grand_shape.hpp, string_motion.hpp, plate.hpp, figures.hpp
//            and piano_figure.hpp (what is tested, and the rules); test_plugin_window.cpp (the hands on the
//            figures); test_plugin_pictures.cpp (the same to look at).

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <ctime>
#include <limits>
#include <memory>
#include <numbers>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <juce_gui_basics/juce_gui_basics.h>

#include "bdsm/assemblies/piano_model.hpp"
#include "bdsm/engine/grand_piano.hpp"

#include "canvas.hpp"
#include "figures.hpp"
#include "grand_shape.hpp"
#include "key_tables.hpp"
#include "piano_drawing.hpp"
#include "piano_figure.hpp"
#include "plate.hpp"
#include "scene.hpp"
#include "signs.hpp"
#include "string_motion.hpp"

namespace {

using bdsm::PianoModel;
using bdsm::output::Vec3;
using bdsm::plugin::piano::Canvas;
using bdsm::plugin::piano::DamperFigure;
using bdsm::plugin::piano::draw_sign;
using bdsm::plugin::piano::Figure;
using bdsm::plugin::piano::GrandShape;
using bdsm::plugin::piano::HammerFigure;
using bdsm::plugin::piano::Horizon;
using bdsm::plugin::piano::kKeys;
using bdsm::plugin::piano::kMaterials;
using bdsm::plugin::piano::kPartials;
using bdsm::plugin::piano::kSigns;
using bdsm::plugin::piano::lies_within;
using bdsm::plugin::piano::partial_pitches;
using bdsm::plugin::piano::PartialTable;
using bdsm::plugin::piano::PianoFigure;
using bdsm::plugin::piano::Place;
using bdsm::plugin::piano::Plate;
using bdsm::plugin::piano::Scene;
using bdsm::plugin::piano::shape_of;
using bdsm::plugin::piano::Sign;
using bdsm::plugin::piano::Spot;
using bdsm::plugin::piano::StringFigure;
using bdsm::plugin::piano::StringMotion;
using bdsm::plugin::piano::TuningFigure;
using bdsm::plugin::piano::Word;

constexpr float kPi = std::numbers::pi_v<float>;
constexpr float kWide = 836.0F, kHigh = 500.0F;  ///< a figure's size in the window [pt]
constexpr std::array<PianoModel, 2> kBoth{PianoModel::grand_211, PianoModel::grand_274};

/// An index as C++'s arrays want it.
constexpr std::size_t at(int i) { return static_cast<std::size_t>(i); }

/// All the ink on a picture, in points squared: 1 is a point that is full.
double ink(const Canvas& c) {
  double sum = 0.0;
  for (int y = 0; y < c.height(); ++y)
    for (const std::uint8_t i : c.row(y)) sum += i;
  return sum / 255.0 / static_cast<double>(c.scale() * c.scale());
}
/// The most on one pixel, 0 to 1.
double darkest(const Canvas& c) {
  int most = 0;
  for (int y = 0; y < c.height(); ++y)
    for (const std::uint8_t i : c.row(y)) most = std::max(most, static_cast<int>(i));
  return most / 255.0;
}
/// Whether two pictures are the same.
bool same(const Canvas& a, const Canvas& b) {
  if (a.width() != b.width() || a.height() != b.height()) return false;
  for (int y = 0; y < a.height(); ++y)
    if (!std::ranges::equal(a.row(y), b.row(y))) return false;
  return true;
}

// ===========================================================================================================
// The canvas
// ===========================================================================================================

// Claim: the ink of a line is its length times its width, in every direction, for lines finer than a pixel
// as well, and at one, one and a half and two pixels to the point; and a corner is no darker than the line.
TEST_CASE("canvas: a line's ink", "[figures]") {
  for (const float scale : {1.0F, 1.5F, 2.0F})
    for (const float wide : {0.6F, 1.0F, 1.6F, 3.0F})
      for (int d = 0; d < 24; ++d) {
        const float turn = 2.0F * kPi * static_cast<float>(d) / 24.0F + 0.013F, length = 71.0F;
        CAPTURE(scale, wide, d);
        Canvas c;
        c.begin(200.0F, 200.0F, scale);
        const Spot a{100.3F, 99.8F}, b{a.x + length * std::cos(turn), a.y + length * std::sin(turn)};
        c.line(std::array{a, b}, {1.0F, wide});
        // Its two ends reach out by half its width, more or less.
        const double expected = static_cast<double>(wide * (length + 0.8F * wide));
        CHECK(std::abs(ink(c) - expected) < 0.05 * expected + 0.4);
      }
  // A zigzag in half ink: where two pieces meet there is no more of it than elsewhere.
  Canvas c;
  c.begin(200.0F, 100.0F, 2.0F);
  std::vector<Spot> zigzag;
  for (int i = 0; i < 40; ++i)
    zigzag.push_back({10.0F + 4.5F * static_cast<float>(i), i % 2 == 0 ? 40.0F : 52.0F});
  c.line(zigzag, {0.5F, 2.0F});
  CHECK(std::abs(darkest(c) - 0.5) < 0.01);
}

// Claim: a shape has the ink of its area, however it lies between the pixels and whichever way round its
// corners come; two that share an edge are one without a seam; a disc is as large as its radius says; and a
// box that is wiped out leaves nothing.
TEST_CASE("canvas: a shape's ink", "[figures]") {
  for (const float shift : {0.0F, 0.31F, 0.5F, 0.77F}) {
    CAPTURE(shift);
    Canvas c;
    c.begin(120.0F, 120.0F, 2.0F);
    std::vector<Spot> five{
        {20.1F + shift, 30.0F}, {90.0F, 22.4F + shift}, {101.7F, 71.0F}, {55.5F, 98.2F}, {18.0F, 70.0F}};
    double area = 0.0;
    for (std::size_t i = 0, j = five.size() - 1; i < five.size(); j = i++)
      area += 0.5 * static_cast<double>(five[j].x * five[i].y - five[i].x * five[j].y);
    c.shape(five), c.fill(1.0F);
    CHECK(std::abs(ink(c) - std::abs(area)) < 0.003 * std::abs(area));
    std::ranges::reverse(five);
    Canvas other;
    other.begin(120.0F, 120.0F, 2.0F);
    other.shape(five), other.fill(1.0F);
    CHECK(std::abs(ink(other) - ink(c)) < 0.02 * ink(c));

    // Two halves of a square along a slanting line.
    Canvas halves, whole;
    halves.begin(80.0F, 80.0F, 2.0F), whole.begin(80.0F, 80.0F, 2.0F);
    const Spot a{10.0F, 10.0F}, b{70.0F, 10.0F}, cc{70.0F, 70.0F}, d{10.0F, 70.0F};
    const Spot p{23.0F + shift, 10.0F}, q{61.0F - shift, 70.0F};
    halves.shape(std::array{a, p, q, d}), halves.shape(std::array{p, b, cc, q}), halves.fill(1.0F);
    whole.shape(std::array{a, b, cc, d}), whole.fill(1.0F);
    CHECK(same(halves, whole));
  }
  Canvas c;
  c.begin(100.0F, 100.0F, 2.0F);
  c.disc({50.2F, 49.9F}, 20.0F, 1.0F);
  CHECK(std::abs(ink(c) - 400.0 * std::numbers::pi) < 8.0);
  c.box({0.0F, 0.0F}, 100.0F, 100.0F, 0.0F);
  CHECK(ink(c) == 0.0);
}

// Claim: what lies beyond the edge is left out and changes nothing else; a picture that is used again begins
// empty; the same calls make the same picture.
TEST_CASE("canvas: beyond the edge", "[figures]") {
  const auto draw = [](Canvas& c) {
    c.begin(100.0F, 60.0F, 2.0F);
    c.line(std::array{Spot{-500.0F, 30.0F}, Spot{800.0F, 30.0F}}, {1.0F, 1.0F});
    c.line(std::array{Spot{-50.0F, -40.0F}, Spot{-10.0F, 900.0F}, Spot{400.0F, 300.0F}}, {1.0F, 2.0F});
    c.shape(std::array{Spot{90.0F, 40.0F}, Spot{400.0F, 40.0F}, Spot{400.0F, 50.0F}, Spot{90.0F, 50.0F}});
    c.fill(1.0F);
    c.disc({-3.0F, 5.0F}, 2.0F, 1.0F);
    c.circle({50.0F, 30.0F}, 500.0F, {1.0F, 1.0F});
    c.glow(std::array{Spot{-20.0F, 10.0F}, Spot{-20.0F, 50.0F}}, 0.5F, 4.0F);
  };
  Canvas c;
  draw(c);
  CHECK(std::abs(ink(c) - (100.0 + 100.0)) < 3.0);  // the first line, and ten by ten of the shape
  const double once = ink(c);
  Canvas used;
  used.begin(300.0F, 300.0F, 1.0F);
  used.disc({40.0F, 40.0F}, 90.0F, 1.0F);
  draw(used);
  CHECK((same(c, used) && ink(used) == once));
  c.begin(100.0F, 60.0F, 2.0F);
  CHECK(ink(c) == 0.0);
  // A place that is no number, whichever end of a line it is and in whichever direction.
  constexpr float kNone = std::numeric_limits<float>::quiet_NaN();
  constexpr Spot kThere{50.0F, 30.0F};
  for (const Spot none : {Spot{kNone, 30.0F}, Spot{50.0F, kNone}, Spot{kNone, kNone}}) {
    c.line(std::array{none, kThere}, {1.0F, 1.0F});
    c.line(std::array{kThere, none}, {1.0F, 1.0F});
    CHECK(ink(c) == 0.0);
  }
}

// Claim: of a line behind others only what stands higher than they do is drawn; and a line can be drawn only
// where a condition holds, and is cut between two of its points where the condition ends.
TEST_CASE("canvas: what is hidden", "[figures]") {
  const std::array front{Spot{0.0F, 50.0F}, Spot{40.0F, 50.0F}, Spot{60.0F, 20.0F}, Spot{100.0F, 20.0F}};
  const std::array level{Spot{0.0F, 35.0F}, Spot{100.0F, 35.0F}};
  Horizon horizon;
  Canvas c;
  c.begin(100.0F, 60.0F, 2.0F);
  horizon.begin(c.width(), c.scale());
  horizon.raise(front, 0.0F);
  c.line(level, {1.0F, 1.0F}, false, &horizon);
  CHECK(std::abs(ink(c) - 50.0) < 1.5);  // up to where the front line is as high
  CHECK((c.row(69)[20] > 100 && c.row(69)[180] == 0));

  c.begin(100.0F, 60.0F, 2.0F);
  std::vector<Spot> pieces;
  for (int i = 0; i <= 25; ++i) pieces.push_back({4.0F * static_cast<float>(i), 35.0F});
  c.line_where(pieces, {1.0F, 1.0F}, [](Spot p) { return p.x > 30.0F && p.x < 61.0F; });
  CHECK(std::abs(ink(c) - 31.8) < 0.5);
  CHECK((c.row(70)[61] > 100 && c.row(70)[56] == 0 && c.row(70)[121] > 100 && c.row(70)[126] == 0));
}

// Claim: what lies within the shapes of another picture is cut out and all the rest stays; a light, which is
// a picture with half as many pixels, is added within them and nowhere else, where it was and with as much
// ink as it has; and a shape so large that its middle is filled in stretches is the same as one of many small
// ones.
TEST_CASE("canvas: pictures over each other", "[figures]") {
  for (const float scale : {1.0F, 1.5F, 2.0F}) {
    CAPTURE(scale);
    Canvas shapes, c;
    shapes.begin(120.0F, 90.0F, scale), c.begin(120.0F, 90.0F, scale);
    const std::array<Spot, 4> hole{{{20.0F, 10.0F}, {100.0F, 14.0F}, {96.0F, 80.0F}, {24.0F, 70.0F}}};
    shapes.shape(hole), shapes.fill(1.0F);
    c.box({0.0F, 0.0F}, 120.0F, 90.0F, 1.0F);
    const double all = ink(c), within = ink(shapes);
    CHECK(std::abs(within - 4788.0) < 6.0);
    c.cut(shapes);
    CHECK(std::abs(ink(c) - (all - within)) < 6.0);
    CHECK((c.row(c.height() / 2)[at(c.width() / 2)] == 0 && c.row(0)[0] == 255));

    Canvas light, lit;
    light.begin(120.0F, 90.0F, 0.5F * scale), lit.begin(120.0F, 90.0F, scale);
    light.disc({60.0F, 45.0F}, 15.0F, 0.5F), light.disc({4.0F, 85.0F}, 3.0F, 1.0F);
    lit.add(light, shapes);
    const double disc = 0.5 * std::numbers::pi * 225.0;
    CHECK(std::abs(ink(lit) - disc) < 0.02 * disc);
    CHECK((lit.row(static_cast<int>(85.0F * scale))[at(static_cast<int>(4.0F * scale))] == 0 &&
           darkest(lit) > 0.49 && darkest(lit) < 0.51));
    double x = 0.0, y = 0.0, sum = 0.0;
    for (int j = 0; j < lit.height(); ++j)
      for (int i = 0; i < lit.width(); ++i) {
        const double much = lit.row(j)[at(i)];
        x += much * (i + 0.5), y += much * (j + 0.5), sum += much;
      }
    CHECK((std::abs(x / sum / static_cast<double>(scale) - 60.0) < 0.2 &&
           std::abs(y / sum / static_cast<double>(scale) - 45.0) < 0.2));

    Canvas large, small;
    large.begin(120.0F, 90.0F, scale), small.begin(120.0F, 90.0F, scale);
    large.shape(hole), large.fill(0.7F);
    for (int i = 0; i < 40; ++i) {  // the same in strips: edges that two of them share cancel
      const auto on = [&hole](int a, int b, float w) {
        return Spot{hole[at(a)].x + w * (hole[at(b)].x - hole[at(a)].x),
                    hole[at(a)].y + w * (hole[at(b)].y - hole[at(a)].y)};
      };
      const float from = static_cast<float>(i) / 40.0F, to = static_cast<float>(i + 1) / 40.0F;
      const std::array<Spot, 4> strip{{on(0, 1, from), on(0, 1, to), on(3, 2, to), on(3, 2, from)}};
      small.shape(strip);
    }
    small.fill(0.7F);
    int most = 0;
    for (int j = 0; j < large.height(); ++j)
      for (int i = 0; i < large.width(); ++i)
        most = std::max(most, std::abs(large.row(j)[at(i)] - small.row(j)[at(i)]));
    CHECK(most <= 1);
  }
}

// ===========================================================================================================
// The signs
// ===========================================================================================================

// Claim: every sign lies within its square, has about the same amount of line as any other, and is another
// picture than all the rest. Method: a picture is known by a number that all its bytes go into (FNV-1a); two
// numbers that differ are two pictures.
TEST_CASE("signs: every one in its square", "[figures]") {
  std::set<std::uint64_t> all;
  for (int s = 0; s < kSigns; ++s) {
    CAPTURE(s);
    Canvas c;
    c.begin(72.0F, 72.0F, 2.0F);
    draw_sign(c, static_cast<Sign>(s), {36.0F, 36.0F}, 48.0F, {1.0F, 1.0F});
    const double line = ink(c);
    CHECK((line > 60.0 && line < 330.0));
    std::uint64_t picture = 14695981039346656037ULL;
    for (int y = 0; y < c.height(); ++y)
      for (int x = 0; x < c.width(); ++x) {
        const std::uint8_t i = c.row(y)[at(x)];
        picture = (picture ^ i) * 1099511628211ULL;
        const bool inside = x >= 23 && x < 121 && y >= 23 && y < 121;
        if (i > 0 && !inside) FAIL("ink beside the square at " << x << ", " << y);
      }
    all.insert(picture);
  }
  CHECK(all.size() == static_cast<std::size_t>(kSigns));
}

// ===========================================================================================================
// The pianos
// ===========================================================================================================

/// How far `p` is from the closed line through `corners` [m].
float from_line(const std::vector<Place>& corners, Place p) {
  float best = 1e9F;
  for (std::size_t i = 0, j = corners.size() - 1; i < corners.size(); j = i++) {
    const Place a = corners[j], b = corners[i];
    const float dx = b.x - a.x, dy = b.y - a.y, n = dx * dx + dy * dy;
    const float t = n > 0.0F ? std::clamp(((p.x - a.x) * dx + (p.y - a.y) * dy) / n, 0.0F, 1.0F) : 0.0F;
    best = std::min(best, std::hypot(p.x - a.x - t * dx, p.y - a.y - t * dy));
  }
  return best;
}

// Claim: each shape is its piano's: as long as its name says, with 88 keys whose strings end on the board, as
// many strings as it has, the lower ones the longer but for the one place where the strings change from the
// bass bridge to the other; the case lies a rim's thickness outside of the board all around behind the keys,
// without a step; and the lines on the board end at its edge.
TEST_CASE("the pianos' shapes", "[figures]") {
  for (const PianoModel model : kBoth) {
    const GrandShape& piano = shape_of(model);
    CAPTURE(static_cast<int>(model));
    CHECK(&piano == &shape_of(model));
    CHECK(piano.model == model);
    CHECK(std::abs(piano.long_m - (model == PianoModel::grand_211 ? 2.11F : 2.74F)) < 0.006F);
    int strings = 0, longer = 0;
    for (int k = 0; k < kKeys; ++k) {
      const GrandShape::Strings& s = piano.strings[at(k)];
      strings += s.count;
      CHECK(s.agraffe.x < s.bridge.x);
      CHECK(lies_within(piano.edge, s.bridge));
      CHECK(std::abs(s.long_m - std::hypot(s.bridge.x - s.agraffe.x, s.bridge.y - s.agraffe.y)) < 1e-6F);
      if (k > 0 && s.long_m > piano.strings[at(k - 1)].long_m) ++longer;
    }
    CHECK(longer == 1);
    CHECK(strings == piano.all_strings);
    CHECK(strings == (model == PianoModel::grand_211 ? 236 : 243));
    CHECK(piano.longest == piano.strings[0].long_m);

    // The case.
    REQUIRE(piano.rim.size() > 20);
    for (const Place& p : piano.edge) CHECK(lies_within(piano.rim, p));
    float farthest = 0.0F;
    for (std::size_t i = 1; i + 1 < piano.rim.size(); ++i) {
      const Place p = piano.rim[i];
      if (p.x < 0.12F) continue;  // beside the keys
      CHECK(std::abs(from_line(piano.edge, p) - 0.075F) < 0.012F);
      farthest = std::max(farthest, p.x);
    }
    CHECK(std::abs(farthest - piano.front - piano.long_m) < 0.004F);

    CHECK((piano.along.size() > 40 && piano.across.size() > 40));
    for (const GrandShape::Ripple& r : piano.along)
      for (const float x : {r.from, r.to}) CHECK(from_line(piano.edge, {x, r.at}) < 1e-4F);
    for (const GrandShape::Ripple& r : piano.across)
      for (const float y : {r.from, r.to}) CHECK(from_line(piano.edge, {r.at, y}) < 1e-4F);
  }
}

// ===========================================================================================================
// What moves
// ===========================================================================================================

/// Where a piano's partials lie.
const PartialTable& pitches(PianoModel model) {
  const auto of = [](PianoModel m) { return partial_pitches(bdsm::engine::GrandPiano::spec_of(m)(48000.0)); };
  static const PartialTable kFirst = of(PianoModel::grand_211), kSecond = of(PianoModel::grand_274);
  return model == PianoModel::grand_274 ? kSecond : kFirst;
}
/// So much in key k's partials [J], less in the higher ones.
void sound(PartialTable& energies, int k, float all) {
  float share = 0.5F;
  for (float& e : energies[at(k)]) e = all * share, share *= 0.5F;
}

// Claim: a string of which the engine says nothing lies still; one that sounds swings by the ratio of its
// partials' energies, sqrt(E)/p, and the louder the farther, and says what it holds; how loud it counts as
// goes with the 0.4th power; a stroke lights it up for two seconds; a partial too fast for a picture is left
// out; and at rest nothing moves any more, although the pitches stay.
TEST_CASE("the strings' motion", "[figures]") {
  StringMotion m;
  m.tune(pitches(PianoModel::grand_211));
  const PartialTable silence{};
  const auto run = [&m](const PartialTable& e, float seconds) {
    for (float t = 0.0F; t < seconds; t += 1.0F / 30.0F) m.hear(e), m.step(1.0F / 30.0F);
  };
  run(silence, 0.5F);
  CHECK_FALSE(m.moves());
  for (int k = 0; k < kKeys; ++k) CHECK((m.loud(k) == 0.0F && m.pull(k) == 0.0F && m.flash(k) == 0.0F));

  PartialTable e{};
  sound(e, 20, 0.018F), sound(e, 45, 0.018F * 1e-3F);
  run(e, 0.5F);
  CHECK(m.moves());
  CHECK(std::abs(m.loud(20) - 1.3F) < 0.01F);
  CHECK(std::abs(m.loud(45) / m.loud(20) - std::pow(1e-3F, 0.4F)) < 0.01F);
  CHECK(std::abs(m.energy_j(20) - 0.018F) < 1e-5F);
  CHECK(std::abs(m.size(20, 1) / m.size(20, 0) - std::sqrt(0.5F) / 2.0F) < 0.01F);
  for (int n = 0; n < StringMotion::kDrawn; ++n) CHECK(std::abs(m.swing(20, n)) <= m.size(20, n));
  CHECK(m.size(19, 0) == 0.0F);

  m.strike(45, 2.5F);
  CHECK((m.flash(45) == 1.0F && m.speed_mps(45) == 2.5F && m.speed_mps(20) == 0.0F));
  run(e, 2.2F);
  CHECK(m.flash(45) < 0.02F);
  CHECK(m.speed_mps(45) == 2.5F);

  // The highest key's upper partials would turn some ten times a second and more.
  sound(e, 87, 0.018F);
  run(e, 0.5F);
  CHECK(m.size(87, 0) > 0.0F);
  CHECK(m.size(87, 13) == 0.0F);

  m.rest();
  CHECK_FALSE(m.moves());
  CHECK((m.loud(20) == 0.0F && m.size(20, 0) == 0.0F));
  run(e, 0.3F);
  CHECK(m.size(20, 0) > 0.0F);
}

// Claim: a board that nobody touches lies still, to the bit; the strings and a finger set it in motion; it
// never moves farther than a picture can show, however loud all strings are and however long the steps;
// beyond its edge nothing moves; and once the strings are silent it comes to rest within half a minute.
TEST_CASE("the board's picture", "[figures]") {
  for (const PianoModel model : kBoth) {
    CAPTURE(static_cast<int>(model));
    const GrandShape& piano = shape_of(model);
    Plate plate(piano);
    StringMotion strings;
    strings.tune(pitches(model));
    const auto highest = [&] {
      float most = 0.0F;
      for (int k = 0; k < kKeys; ++k) most = std::max(most, std::abs(plate.height_at_key(k)));
      return most;
    };
    for (int i = 0; i < 30; ++i) plate.step(strings, 1.0F / 30.0F);
    CHECK((!plate.moves() && highest() == 0.0F));

    // Places so far beyond the edge that no point of the grid around them is on the board.
    std::vector<Plate::Corner> beyond;
    for (float x = -0.07F; x < piano.tail + 0.07F; x += 0.031F)
      for (float y = -0.07F; y < piano.broad + 0.07F; y += 0.031F) {
        bool near = false;
        for (const float dx : {-0.025F, 0.0F, 0.025F})
          for (const float dy : {-0.025F, 0.0F, 0.025F})
            near = near || lies_within(piano.edge, {x + dx, y + dy});
        if (!near) beyond.push_back(plate.corner_of({x, y}));
      }
    REQUIRE(beyond.size() > 100);
    int moved_beyond = 0;

    PartialTable all{};
    for (int k = 0; k < kKeys; ++k) sound(all, k, 0.5F);
    float most = 0.0F;
    for (int i = 0; i < 300; ++i) {
      if (i % 40 == 0)
        for (int k = 0; k < kKeys; ++k) strings.strike(k, 6.0F);
      const float step = i % 7 == 0 ? 0.1F : 1.0F / 30.0F;
      strings.hear(all), strings.step(step), plate.step(strings, step);
      most = std::max(most, highest());
      for (const Plate::Corner& c : beyond) moved_beyond += plate.height(c) != 0.0F ? 1 : 0;
    }
    CHECK(moved_beyond == 0);
    CAPTURE(most, plate.moves());
    CHECK((plate.moves() && most > 0.02F && most <= Plate::kHighest));

    // Silent: it goes on for a while.
    const PartialTable none{};
    int steps = 0;
    for (; steps < 60 * 30 && plate.moves(); ++steps)
      strings.hear(none), strings.step(1.0F / 30.0F), plate.step(strings, 1.0F / 30.0F);
    CAPTURE(steps);
    CHECK((steps > 30 && steps < 45 * 30));

    const Place middle = piano.strings[40].bridge;
    plate.touch(middle, 0.11F);
    plate.step(strings, 1.0F / 30.0F);
    CHECK((plate.moves() && std::abs(plate.height(plate.corner_of(middle))) > 0.01F));
    plate.rest();
    CHECK((!plate.moves() && plate.height(plate.corner_of(middle)) == 0.0F));
  }
}

// ===========================================================================================================
// The figures
// ===========================================================================================================

/// A piano that somebody plays, and what is drawn from it.
struct Set {
  StringMotion strings;          ///< its strings
  std::unique_ptr<Plate> board;  ///< its board
  Scene scene;                   ///< the scene
  Canvas canvas;                 ///< the last picture
  std::vector<Word> words;       ///< and its words

  /// That piano, silent, with the usual microphones and in equal temperament.
  explicit Set(PianoModel model = PianoModel::grand_211) : board(new Plate(shape_of(model))) {
    strings.tune(pitches(model));
    scene.piano = &shape_of(model), scene.strings = &strings, scene.board = board.get();
    const bdsm::PianoSpec spec = bdsm::engine::GrandPiano::spec_of(model)(48000.0);
    for (int k = 0; k < kKeys; ++k) {
      scene.hammer_kg[at(k)] = static_cast<float>(spec.keys[at(k)].key.hammer.mass_kg);
      scene.struck_at[at(k)] = static_cast<float>(spec.keys[at(k)].key.hammer.strike_position);
      scene.damped[at(k)] = k < 68;
    }
    for (int n = 0; n < 12; ++n) scene.cents[at(n)] = 100.0F * static_cast<float>(n);
    scene.mics = scene.mics.at(model);
  }
  /// The figure as large as in the window.
  void draw(Figure& figure, float scale = 1.0F) {
    canvas.begin(kWide, kHigh, scale);
    words.clear();
    figure.draw(canvas, scene, words);
  }
  /// So many pictures, a thirtieth of a second apart.
  void run(Figure& figure, int pictures) {
    for (int i = 0; i < pictures; ++i) {
      scene.time_s += 1.0F / 30.0F, scene.step_s = 1.0F / 30.0F;
      draw(figure);
    }
  }
};

// Claim: in the figures of the strings, the hammers and the dampers every key has a place of its own, those
// of the strings and the dampers from the lowest at the bottom to the highest at the top; beside the figure
// there is none; and in that of the hammers a key's place is where its own ray is. Method for the last: what
// is another one in the picture when only this key's hammer weighs nothing, and the middle of that.
TEST_CASE("figures: the key under a place", "[figures]") {
  for (const PianoModel model : kBoth) {
    Set s(model);
    StringFigure tower;
    s.draw(tower);
    int last = kKeys;
    for (float y = 0.0F; y < kHigh; y += 0.5F) {
      const int k = tower.key_at({0.5F * kWide, y});
      if (k < 0) continue;
      CHECK((k == last || k == last - 1));
      last = k;
    }
    CHECK(last == 0);
    CHECK(tower.key_at({3.0F, 300.0F}) == -1);
    CHECK(tower.key_at({0.5F * kWide, 10.0F}) == -1);
    CHECK((tower.on_string(0, {60.0F, 480.0F}) && !tower.on_string(87, {60.0F, 60.0F})));

    DamperFigure moon;
    s.draw(moon);
    last = -1;
    std::set<int> found;
    for (float y = kHigh; y > 0.0F; y -= 0.5F)
      if (const int k = moon.key_at({0.5F * kWide, y}); k >= 0) {
        CHECK(k >= last);
        last = k;
        found.insert(k);
      }
    CHECK(found.size() == static_cast<std::size_t>(kKeys));
    CHECK(moon.key_at({4.0F, 4.0F}) == -1);

    HammerFigure sun;
    s.draw(sun);
    found.clear();
    for (int d = 0; d < 720; ++d) {
      const float turn = 2.0F * kPi * (static_cast<float>(d) + 0.5F) / 720.0F;
      const int k =
          sun.key_at({0.5F * kWide + 190.0F * std::sin(turn), 0.5F * kHigh - 190.0F * std::cos(turn)});
      REQUIRE((k >= 0 && k < kKeys));
      found.insert(k);
    }
    CHECK(found.size() == static_cast<std::size_t>(kKeys));
    CHECK(sun.key_at({0.5F * kWide, 0.5F * kHigh}) == -1);
    const Canvas usual = s.canvas;
    for (int k = 0; k < kKeys; ++k) {
      const float weighs = std::exchange(s.scene.hammer_kg[at(k)], 0.0F);
      s.draw(sun);
      s.scene.hammer_kg[at(k)] = weighs;
      double much = 0.0, across = 0.0, down = 0.0;
      for (int y = 0; y < usual.height(); ++y)
        for (int x = 0; x < usual.width(); ++x) {
          const double d = std::abs(int{usual.row(y)[at(x)]} - int{s.canvas.row(y)[at(x)]});
          much += d, across += d * (x + 0.5), down += d * (y + 0.5);
        }
      CAPTURE(k, much);
      REQUIRE(much > 0.0);
      CHECK(sun.key_at({static_cast<float>(across / much), static_cast<float>(down / much)}) == k);
    }
  }
}

// Claim: the pedal goes from one end of the dampers' figure to the other, and no farther; with it down the
// circle is full; the more of the pedal, the more light.
TEST_CASE("figures: the pedal", "[figures]") {
  Set s;
  DamperFigure moon;
  s.draw(moon);
  CHECK((moon.pedal_at({0.0F, 200.0F}) == 0.0F && moon.pedal_at({kWide, 200.0F}) == 1.0F));
  CHECK(std::abs(moon.pedal_at({0.5F * kWide, 10.0F}) - 0.5F) < 1e-4F);
  double last = 0.0;
  for (const float pedal : {0.0F, 0.4F, 0.5F, 0.6F, 1.0F}) {
    s.scene.pedal = pedal;
    s.draw(moon);
    CAPTURE(pedal);
    CHECK(ink(s.canvas) >= last);
    last = ink(s.canvas);
  }
  s.scene.pedal = 0.0F;
  s.draw(moon);
  CHECK(last > 1.3 * ink(s.canvas));
}

// Claim: each of the twelve notes lies where the tuning puts it on the circle, the C at the top; what a place
// on the circle stands for is the note's own number of cents; a fifth that is pure is drawn as a line that
// doesn't move, and one that isn't does.
TEST_CASE("figures: the notes on their circle", "[figures]") {
  Set s;
  s.scene.cents[4] = 386.3F, s.scene.cents[7] = 702.0F;
  TuningFigure star;
  s.draw(star);
  std::array<Spot, 12> middle{};
  std::array<int, 12> seen{};
  for (float y = 0.0F; y < kHigh; y += 1.0F)
    for (float x = 0.0F; x < kWide; x += 1.0F)
      if (const int n = star.note_at({x, y}); n >= 0) {
        REQUIRE(n < 12);
        middle[at(n)].x += x, middle[at(n)].y += y, ++seen[at(n)];
      }
  for (int n = 0; n < 12; ++n) {
    CAPTURE(n);
    REQUIRE(seen[at(n)] > 100);
    const auto count = static_cast<float>(seen[at(n)]);
    const Spot p{middle[at(n)].x / count, middle[at(n)].y / count};
    CHECK(std::abs(std::remainder(star.cents_at(p) - s.scene.cents[at(n)], 1200.0F)) < 1.5F);
    CHECK(std::hypot(p.x - 0.5F * kWide, p.y - 0.5F * kHigh) > 120.0F);
    if (n == 0) CHECK((p.y < 0.5F * kHigh && std::abs(p.x - 0.5F * kWide) < 1.0F));
  }

  // From one picture to a later one, what has changed within the circle.
  const auto change = [&s, &star] {
    s.run(star, 1);
    const Canvas first = s.canvas;
    s.run(star, 7);
    int pixels = 0;
    for (int y = 0; y < first.height(); ++y)
      for (int x = 0; x < first.width(); ++x) pixels += first.row(y)[at(x)] != s.canvas.row(y)[at(x)] ? 1 : 0;
    return pixels;
  };
  for (int n = 0; n < 12; ++n) s.scene.cents[at(n)] = 100.0F * static_cast<float>(n);
  const int equal = change();
  // Eleven pure fifths, one after the other from the E flat on: the twelfth has to take all that is over.
  for (int i = 0; i < 12; ++i)
    s.scene.cents[at((3 + 7 * i) % 12)] = std::fmod(294.135F + static_cast<float>(i) * 701.955F, 1200.0F);
  const int pure = change();
  CAPTURE(equal, pure);
  CHECK((equal > 1000 && pure > 0 && pure < equal / 4));
}

// Claim: when nothing sounds, moves or is touched, two pictures are the same: every figure comes to rest.
// Method: the two that the piano is in turn a little to and fro, so they are held there by no time passing.
TEST_CASE("figures: still when nothing happens", "[figures]") {
  Set s;
  StringFigure tower;
  HammerFigure sun;
  DamperFigure moon;
  PianoFigure board, mics;
  mics.show_mics(true);
  for (Figure* const f : std::initializer_list<Figure*>{&tower, &sun, &moon, &board, &mics}) {
    s.scene.step_s = 0.0F;
    s.draw(*f);
    const Canvas first = s.canvas;
    s.draw(*f);
    CHECK(same(first, s.canvas));
    CHECK(ink(first) > 500.0);
  }
}

/// The places of the picture at which `is(place)` is true, and their middle.
template <class F>
std::optional<Spot> middle_where(F&& is) {
  double x = 0.0, y = 0.0;
  int n = 0;
  for (float py = 0.0F; py < kHigh; py += 2.0F)
    for (float px = 0.0F; px < kWide; px += 2.0F)
      if (is(Spot{px, py})) x += static_cast<double>(px), y += static_cast<double>(py), ++n;
  if (n == 0) return std::nullopt;
  return Spot{static_cast<float>(x / n), static_cast<float>(y / n)};
}

// Claim: from any side, each of the four microphones is found where it stands: the place of the piano under
// it, at its height, is its own; the picture shows all of them, for either piano; one meter up is one meter.
TEST_CASE("figures: the piano and its microphones", "[figures]") {
  for (const PianoModel model : kBoth)
    for (const PianoFigure::Look look :
         {PianoFigure::kSlant, PianoFigure::kAbove, PianoFigure::Look{0.4F, 0.7F}}) {
      Set s(model);
      // Each by itself, so that none hides another.
      s.scene.mics.stand(0).at.place = {0.2, 0.2, 0.4}, s.scene.mics.stand(1).at.place = {0.9, 1.3, 0.8};
      s.scene.mics.stand(2).at.place = {1.8, 2.4, 1.2}, s.scene.mics.stand(3).at.place = {-0.8, 0.7, 1.0};
      PianoFigure figure;
      figure.show_mics(true);
      figure.look_at_once(look);
      figure.hold(true);
      s.run(figure, 40);
      s.draw(figure);
      for (int m = 0; m < 4; ++m) {
        CAPTURE(static_cast<int>(model), look.turn, look.tilt, m);
        const std::optional<Spot> p = middle_where([&](Spot q) { return figure.mic_at(q) == m; });
        REQUIRE(p.has_value());
        const Vec3 is = s.scene.mics.stand(m).at.place;
        const std::optional<Place> under = figure.at(*p, static_cast<float>(is.z));
        REQUIRE(under.has_value());
        const double off =
            std::hypot(static_cast<double>(under->x) - is.x, static_cast<double>(under->y) - is.y);
        CHECK(off < 0.06);
      }
    }
}

// Claim: the ring has the signs of twelve materials, each found where it is drawn; a hand that turns it by so
// many signs has it turned by as many, and once it has let go the ring comes back to spruce; a place on it is
// no place on the board, and the piano's middle is one.
TEST_CASE("figures: the piano and its ring", "[figures]") {
  for (const PianoModel model : kBoth) {
    Set s(model);
    PianoFigure figure;
    s.run(figure, 60);
    std::set<int> found;
    for (float y = 0.0F; y < kHigh; y += 3.0F)
      for (float x = 0.0F; x < kWide; x += 3.0F)
        if (const int m = figure.material_at({x, y}); m >= 0) found.insert(m);
    CAPTURE(static_cast<int>(model), found.size());
    CHECK((found.size() >= 9 && *found.begin() == 0 && *found.rbegin() < kMaterials));
    const std::optional<Spot> front = middle_where([&](Spot q) { return figure.material_at(q) == 0; });
    REQUIRE(front.has_value());
    CHECK(figure.on_ring(*front).has_value());
    CHECK(front->y > 0.6F * kHigh);

    figure.turn_ring(2.0F);
    s.run(figure, 2);
    CHECK(std::abs(figure.ring() - 2.0F) < 1e-3F);
    const std::optional<Spot> gone = middle_where([&](Spot q) { return figure.material_at(q) == 0; });
    CHECK((!gone || std::hypot(gone->x - front->x, gone->y - front->y) > 60.0F));
    figure.let_ring_go();
    s.run(figure, 90);
    CHECK(std::abs(figure.ring()) < 0.02F);

    const Place middle = s.scene.piano->middle;
    const std::optional<Spot> there = middle_where([&](Spot q) {
      const std::optional<Place> p = figure.at(q, 0.0F);
      return p && std::hypot(p->x - middle.x, p->y - middle.y) < 0.03F;
    });
    REQUIRE(there.has_value());
    CHECK_FALSE(figure.on_ring(*there).has_value());
    CHECK(lies_within(s.scene.piano->edge, middle));
  }
}

// Claim: the piano is the main thing in its picture: seen from the usual side its case takes more than half
// of the picture's width and height, for either piano, and nothing of the board is cut off. From every side
// the whole of it is in the picture, the ring and the chosen material's disc as well.
TEST_CASE("figures: the piano fills its picture", "[figures]") {
  for (const PianoModel model : kBoth) {
    Set s(model);
    PianoFigure figure;
    s.run(figure, 60);
    float left = 1e9F, right = -1e9F, top = 1e9F, foot = -1e9F;
    for (float y = 0.0F; y < kHigh; y += 2.0F)
      for (float x = 0.0F; x < kWide; x += 2.0F)
        if (const std::optional<Place> p = figure.at({x, y}, 0.0F); p && lies_within(s.scene.piano->rim, *p))
          left = std::min(left, x), right = std::max(right, x), top = std::min(top, y),
          foot = std::max(foot, y);
    CAPTURE(static_cast<int>(model), left, right, top, foot);
    CHECK((right - left > 0.5F * kWide && foot - top > 0.5F * kHigh));
    CHECK((left > 2.0F && right < kWide - 3.0F && top > 2.0F && foot < kHigh - 3.0F));

    for (const PianoFigure::Look look :
         {PianoFigure::kSlant, PianoFigure::kAbove, PianoFigure::kFront, PianoFigure::kSide}) {
      PianoFigure from_there;
      from_there.look_at_once(look);
      s.run(from_there, 60);
      int beyond = 0;
      for (int y = 0; y < s.canvas.height(); ++y)
        for (int x = 0; x < s.canvas.width(); ++x)
          if (x < 2 || y < 2 || x >= s.canvas.width() - 2 || y >= s.canvas.height() - 2)
            beyond += s.canvas.row(y)[at(x)];
      CAPTURE(look.turn, look.tilt);
      CHECK(beyond == 0);
    }
  }
}

// Not a test: how long a picture of each figure takes, at two pixels to the point, with a piano on which all
// keys sound. Hidden; -c "211 soundboard" does one of them.
TEST_CASE("figures: how long a picture takes", "[.figures-time]") {
  // The processor's time, not the clock's: something else may be computing beside it.
  const auto ms = [](auto&& work) {
    const std::clock_t began = std::clock();
    work();
    return 1000.0 * static_cast<double>(std::clock() - began) / static_cast<double>(CLOCKS_PER_SEC);
  };
  for (const char* const name : {"strings", "hammers", "dampers", "soundboard", "microphones", "tuning"})
    for (const PianoModel model : kBoth) {
      const std::string title = std::string(model == PianoModel::grand_211 ? "211 " : "274 ") + name;
      DYNAMIC_SECTION(title) {
        Set s(model);
        PartialTable all{};
        for (int k = 0; k < kKeys; ++k) sound(all, k, 0.002F);
        s.scene.mics_play = true;
        StringFigure tower;
        HammerFigure sun;
        DamperFigure moon;
        PianoFigure piano;
        TuningFigure star;
        piano.show_mics(title.ends_with("microphones"));
        Figure& figure = title.ends_with("strings")   ? static_cast<Figure&>(tower)
                         : title.ends_with("hammers") ? static_cast<Figure&>(sun)
                         : title.ends_with("dampers") ? static_cast<Figure&>(moon)
                         : title.ends_with("tuning")  ? static_cast<Figure&>(star)
                                                      : static_cast<Figure&>(piano);
        double picture = 0.0, motion = 0.0;
        constexpr int kPictures = 100;
        for (int i = 0; i < kPictures; ++i) {
          s.scene.time_s += 1.0F / 30.0F, s.scene.step_s = 1.0F / 30.0F;
          if (i % 15 == 0) s.strings.strike(20 + i / 2, 4.0F);
          motion += ms([&] {
            s.strings.hear(all), s.strings.step(1.0F / 30.0F);
            s.board->step(s.strings, 1.0F / 30.0F);
          });
          picture += ms([&] { s.draw(figure, 2.0F); });
        }
        std::printf("%-16s a picture %6.2f ms, the motion %5.2f ms\n", title.c_str(), picture / kPictures,
                    motion / kPictures);
      }
    }
}

}  // namespace
