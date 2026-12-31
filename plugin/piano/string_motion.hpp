#pragma once
// -- Plugin / StringMotion: the strings' motion, slowed down until one can see it ---------------------------
// OBJECT:    StringMotion, what every string of the piano does in the window's figures: how far each of its
//            partials swings and where it is in its swing, how loud the string is, and how lately it was
//            struck.
// INVARIANT: how loud a string is, and how its partials share that, is what the engine says and nothing else:
//            a string of which it says nothing lies still. Only the time is the picture's own.
// ENFORCED:  test: test_plugin_figures.cpp ("the strings' motion").
// SEE:       key_tables.hpp (the energies, and where a string's partials lie); partial_watch.hpp (where they
//            come from); figures.hpp (the strings' figure); plate.hpp (the board that they set in motion).
//
// Fifteen times a second the engine says what energy each partial of each string holds. To see a string swing
// one needs more: the lowest one goes back and forth 27 times a second, the highest one 4186 times, and a
// window makes thirty pictures. So the picture slows all of them down, the high ones more than the low ones,
//
//   turns a second of the first partial    v = 0.34 (f1 / 27.5 Hz)^0.34
//
// from a third of a turn for the lowest string to not quite two for the highest one. Partial p goes about p
// times as fast. Not quite p times: in a stiff string the high partials run ahead (string_modes.hpp), and the
// wave that the hammer sends off falls apart as it travels. In sound that takes some hundred periods. In a
// picture that shows one period in a second nobody would wait for it, so here the partials run ahead sixty
// times as much:
//
//   turns a second of partial p            n = p v sqrt(1 + 60 (s^2 - 1)),     s = f_p / (p f1)
//
// What swings faster than the pictures can follow is left out.
//
// How far. The energy of a partial that swings by a at the frequency f goes with (a f)^2. So the partials'
// swings are to each other as sqrt(E_p) / p. All together are as large as the string is loud,
//
//   loud = 1.3 (E / 18 mJ)^0.4             1 is a firm stroke, 0.02 the least that counts as sounding
//
// a little flatter than the true square root, so that soft playing can be seen as well.

#include <array>
#include <cstddef>

#include "key_tables.hpp"

namespace bdsm::plugin::piano {

/// The motion of all strings (the overview). The message thread.
class StringMotion {
 public:
  static constexpr int kDrawn = 14;        ///< so many partials of each string are drawn, the lowest ones
  static constexpr float kSounds = 0.02F;  ///< from this loudness on a string counts as sounding

  /// The strings' partials lie here from now on [Hz].
  void tune(const PartialTable& hz);
  /// Every partial holds this much now [J].
  void hear(const PartialTable& energies);
  /// The hammer has just struck this key's strings at this speed [m/s]: their swing begins anew.
  void strike(int key, float speed_mps);
  /// So much later [s].
  void step(float dt_s);
  /// Every string lies still.
  void rest();

  /// How far partial n + 1 of this key swings,
  [[nodiscard]] float size(int key, int n) const noexcept { return of(key).size[at(n)]; }
  /// and where it is within that now, between its negative and itself.
  [[nodiscard]] float swing(int key, int n) const noexcept { return of(key).swing[at(n)]; }
  /// How loud the key's strings are (the overview).
  [[nodiscard]] float loud(int key) const noexcept { return of(key).loud; }
  /// What they hold [J].
  [[nodiscard]] float energy_j(int key) const noexcept { return of(key).energy; }
  /// 1 when they have just been struck, and within two seconds nothing.
  [[nodiscard]] float flash(int key) const noexcept { return of(key).flash; }
  /// The last hammer's speed [m/s]; 0: there was none.
  [[nodiscard]] float speed_mps(int key) const noexcept { return of(key).speed; }
  /// How the strings pull at their bridge now, as a picture's plate needs it.
  [[nodiscard]] float pull(int key) const noexcept { return of(key).pull; }
  /// Whether anything can be seen to move.
  [[nodiscard]] bool moves() const noexcept { return moves_; }

 private:
  /// A number for each partial that is drawn.
  using Partials = std::array<float, kDrawn>;
  /// One key's strings, which move as one.
  struct Key {
    Partials turns{};     ///< each partial's turns a second; 0: too fast for the picture
    Partials wanted{};    ///< its swing by the engine's last word
    Partials size{};      ///< size(), on its way there
    Partials phase{};     ///< where it is in its turn, from 0 to 1
    Partials swing{};     ///< swing()
    float energy = 0.0F;  ///< energy_j()
    float loud = 0.0F;    ///< loud()
    float flash = 0.0F;   ///< flash()
    float speed = 0.0F;   ///< speed_mps()
    float pull = 0.0F;    ///< pull()
  };
  /// An index as C++'s arrays want it.
  static constexpr std::size_t at(int i) noexcept { return static_cast<std::size_t>(i); }
  /// This key's.
  [[nodiscard]] const Key& of(int key) const noexcept { return keys_[at(key)]; }

  std::array<Key, kKeys> keys_;  ///< A0 first
  bool moves_ = false;           ///< moves()
};

}  // namespace bdsm::plugin::piano
