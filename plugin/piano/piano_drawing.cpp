// -- Plugin / PianoDrawing: which piano has which -----------------------------------------------------------
// OBJECT:    drawing_of() (piano_drawing.hpp).
// INVARIANT: that header's.
// ENFORCED:  test: as piano_drawing.hpp says.
// SEE:       piano_drawing.hpp (what a drawing has).

#include "piano_drawing.hpp"

namespace bdsm::plugin::piano {

/// The next piano's goes behind these.
const PianoDrawing& drawing_of(PianoModel model) noexcept {
  return model == PianoModel::grand_274 ? kGrand274Drawing : kGrand211Drawing;
}

}  // namespace bdsm::plugin::piano
