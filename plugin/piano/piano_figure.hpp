#pragma once
// -- Plugin / PianoFigure: the piano in space, over its ring ------------------------------------------------
// OBJECT:    PianoFigure, two of the window's six figures: the piano with its soundboard, over a ring with
//            the signs of what a soundboard could be made of, and the same piano with its microphones, over
//            circles one, two and three meters from its middle.
// INVARIANT: everything stands where it is, in one perspective: the board's edge, the case and the
//            microphones in the engine's own frame; what lies under a place of the picture (at()) is what has
//            been drawn there; the lines of the board never cross each other.
// ENFORCED:  test: test_plugin_figures.cpp ("figures: the piano ...").
// SEE:       figures.hpp (the other four); grand_shape.hpp (the lines); plate.hpp (what the board does);
//            stage.hpp (what a hand does here).
//
// The camera stands on a sphere around the piano's middle and looks at it: `turn` is where it stands around
// it, `tilt` how high. The picture is always as large as the space allows, so what matters stays in it: with
// the microphones all of them, else the ring. It glides to where it should be.
//
// The board is fifty parallel lines, which lie across the look. Where it rises, a line rises, and hides what
// lies behind it (canvas.hpp, Horizon).
//
// The ring lies below the piano, and the piano stands over it as if it were of smoked glass: beside the piano
// the ring is sharp, and where one looks through the piano it is soft and faint. That takes three pictures:
// the ring with sharp lines, from which the piano's outline is cut out; the ring with soft ones; and the
// piano's outline, through which the soft ones are added at the end.
//
// The ring's signs. The one in front is what the board is made of. A hand can turn the ring, and it comes
// back to spruce: a board of another material has to be computed first, and none has been. Between the piano
// and the ring stand the keys as eighty-eight points, each as high as its strings are loud.

#include <array>
#include <optional>
#include <vector>

#include "scene.hpp"
#include "signs.hpp"

namespace bdsm::plugin::piano {

/// The piano (the overview).
class PianoFigure final : public Figure {
 public:
  /// Where the camera stands.
  struct Look {
    float turn = 0.0F;  ///< around the piano [rad]
    float tilt = 0.0F;  ///< and above it: 0 at its height, a quarter of a turn right over it [rad]
  };
  /// A few good ones: across the keys' corner, from above, from the keys, from the open side.
  static constexpr Look kSlant{-1.97F, 0.54F}, kAbove{-1.5708F, 1.53F}, kFront{3.1416F, 0.42F},
      kSide{-1.5708F, 0.20F};
  static constexpr float kFloor = -0.17F;  ///< the ring's height [m], from the board

  /// With its ring, or with its microphones?
  void show_mics(bool on) noexcept { with_mics_ = on; }
  /// The piano as the camera sees it now, which goes a step on its way.
  void draw(Canvas& on, const Scene& scene, std::vector<Word>& words) override;

  /// The camera glides there.
  void look_from(Look look) noexcept { to_ = look; }
  /// A hand has it, and puts it here at once.
  void look_at_once(Look look) noexcept;
  /// Where it is, or is going to.
  [[nodiscard]] Look look() const noexcept { return to_ ? *to_ : look_; }
  /// While a hand has something the picture's size and place don't change.
  void hold(bool on) noexcept { held_ = on; }

  /// The place of the piano at this height [m] that lies under `p`; none if the look doesn't meet it.
  [[nodiscard]] std::optional<Place> at(Spot p, float height) const;
  /// How many meters a point of the picture is there, straight up and down, at the piano's middle.
  [[nodiscard]] float meters_per_point() const noexcept { return far_ / scale_; }

  /// A hand turns the ring by so many signs from where it has taken it; and lets it go.
  void turn_ring(float signs) noexcept { ring_ = signs, ring_held_ = true; }
  /// It comes back by itself.
  void let_ring_go() noexcept { ring_held_ = false; }
  /// How many signs it is turned now.
  [[nodiscard]] float ring() const noexcept { return ring_; }
  /// Where on the ring `p` is [rad]; nothing if it is beside it.
  [[nodiscard]] std::optional<float> on_ring(Spot p) const;
  /// The material whose sign lies at `p`; -1: none does.
  [[nodiscard]] int material_at(Spot p) const;
  /// The microphone that lies at `p`; -1: none does.
  [[nodiscard]] int mic_at(Spot p) const;

 private:
  /// A place in the piano's frame [m].
  struct Point {
    float x = 0.0F;  ///< toward the tail
    float y = 0.0F;  ///< toward the treble
    float z = 0.0F;  ///< up from the board
  };
  /// The camera: where it is, and its three axes, forward, to the right and up, in a frame with y the other
  /// way round and the piano's middle at 0.
  struct Camera {
    std::array<float, 3> eye{}, forward{}, right{}, up{};
  };
  /// A line on the board, with the plate's corners along it.
  struct Track {
    std::vector<Place> place;           ///< its points
    std::vector<Plate::Corner> corner;  ///< and where they are on the plate
  };
  static constexpr int kAlong = 76;  ///< so many points has a line on the board

  /// Where a point is in the picture; `far` its distance from the camera.
  [[nodiscard]] Spot spot(Point p, float* far = nullptr) const;
  /// The place at the distance r from the piano's middle in the direction `turn`.
  [[nodiscard]] Place around(float r, float turn) const;
  /// The camera for this picture: a step on its way.
  void move_camera(const Canvas& on, const Scene& scene);
  /// This piano's lines on the board, if it isn't the last one's.
  void lay_tracks(const Scene& scene);
  /// A circle around the piano's middle, sharp or soft.
  void hoop(Canvas& on, float r, float tone, bool soft);
  /// The ring with its signs and the keys' points, sharp or soft.
  void draw_ring(Canvas& on, const Scene& scene, bool soft);
  /// The circles of the microphones' picture.
  void draw_meters(Canvas& on, bool soft);
  /// And how far away each is.
  void name_meters(Canvas& on, std::vector<Word>& words);
  /// The board's lines, from the nearest one on.
  void draw_board(Canvas& on, const Scene& scene);
  /// The keys: a row of lines, those that are down filled.
  void draw_keys(Canvas& on, const Scene& scene);
  /// Which sides of the case face the camera.
  void find_sides();
  /// The outline of the whole piano, as one shape.
  void add_outline(Canvas& on);
  /// The sides that face the camera, over what lies behind them, and their edges.
  void draw_case(Canvas& on);
  /// The sign in front, on a disc, over everything.
  void draw_chosen(Canvas& on, const Scene& scene);
  /// The microphones with their patterns.
  void draw_mics(Canvas& on, const Scene& scene, std::vector<Word>& words);

  bool with_mics_ = false;                     ///< show_mics()
  const GrandShape* piano_ = nullptr;          ///< the last picture's
  Camera camera_;                              ///< likewise
  Look look_ = kSlant;                         ///< where the camera is
  std::optional<Look> to_;                     ///< where it glides to
  float sway_s_ = 0.0F;                        ///< how long there has been something to see [s]
  float far_ = 0.0F;                           ///< its distance from the middle [m]; 0: no picture yet
  float scale_ = 1.0F;                         ///< the picture's scale at a distance of a meter [pt]
  Spot origin_;                                ///< where the middle of the look is [pt]
  bool held_ = false;                          ///< hold()
  float ring_ = 0.0F;                          ///< ring()
  bool ring_held_ = false;                     ///< a hand has it
  float ring_turn_ = kSlant.turn;              ///< where the ring's front is: it follows the camera [rad]
  std::array<Spot, kMaterials> sign_at_{};     ///< where the signs are [pt]
  std::array<float, kMaterials> sign_size_{};  ///< and how large
  std::array<Spot, engine::MicRig::kMics> mic_at_{};  ///< and the microphones

  std::vector<Track> along_, across_;  ///< the board's lines
  std::vector<bool> faces_us_;         ///< find_sides()
  std::vector<Spot> line_, side_;      ///< what is being drawn
  std::vector<float> high_;            ///< how high the points of a line are [m]
  Horizon front_;                      ///< the board's lines in front
  Canvas outline_, soft_;              ///< the two other pictures (the overview)
};

}  // namespace bdsm::plugin::piano
