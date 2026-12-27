#pragma once
// -- Assemblies / Piano model: which piano -----------------------------------------------------------------
// OBJECT:    PianoModel, the pianos that the engine has tables of; first_treble_note, the one number of a
//            piano that its strings, its dampers and its board all ask for.
// INVARIANT: a header without a table and without any other type of the piano, so that dampers.hpp and
//            board_standin.hpp, which piano_tables.hpp needs or stands beside, can name a piano too.
// ENFORCED:  structural: it includes nothing of the project but config.hpp.
// SEE:       piano_tables.hpp (what a piano's table holds) and piano_tables.cpp (the tables); piano_spec.hpp
//            (a whole piano of one model); tools/bdsmtools/render/piano_scene.py (a scene names its piano).
//
// A piano is known by its size, not by its maker: the tables say whose measures they are.
//
// What another piano brings: a value of PianoModel; its 88 rows of strings, its hammers if it has its own,
// and its first treble note (piano_tables.cpp); a sub-step table, measured by a tool
// (tools/bdsmtools/analysis/substep_table.py); a board (default_board_standin lands any piano's strings on
// the stand-in's plate; the concert grand is to have its own, ADR-0010); and its name in the bindings
// (bdsmcore.cpp) and in the scenes (piano_scene.py, MODELS).

#include <cstdint>

#include "bdsm/config.hpp"

namespace bdsm {

/// The pianos whose strings and hammers the engine knows. A scene names the one it plays. A number that is
/// none of them counts as the first one in every table, and Piano::invalid_field refuses a specification with
/// it.
enum class PianoModel : std::uint8_t {
  grand_211,  ///< a grand of 211 cm, with the strings of a Steinway B
  grand_274,  ///< a concert grand of 274 cm, with the strings of one built in Hamburg
};
/// How many there are: the size of a table with a row for each.
inline constexpr int kPianoModels = 2;

/// The lowest MIDI note whose strings run to the long (treble) bridge; those below it end on the bass bridge.
/// 41 (F2) for both grands, whose bass bridge carries the wound strings.
[[nodiscard]] int first_treble_note(PianoModel model = PianoModel::grand_211) noexcept;

}  // namespace bdsm
