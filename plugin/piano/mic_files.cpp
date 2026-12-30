// -- Plugin / Microphones' files: the search in a folder ----------------------------------------------------
// OBJECT:    MicFiles::find (mic_files.hpp).
// INVARIANT: that header's.
// ENFORCED:  test: as mic_files.hpp says.
// SEE:       mic_files.hpp (the names and the folder); grand_microphones.hpp (misfit()).

#include "mic_files.hpp"

#include <string_view>
#include <utility>

#include "bdsm/engine/grand_microphones.hpp"

namespace bdsm::plugin::piano {

/// Every file whose name ends as a board's does, with the air's file beside it; the first pair that says it
/// was made for this soundboard. A pair for another one is no fault: the other piano's lies there by right.
/// That there are such is said if there is no better one; a file that cannot be read is named. A pair without
/// the metal is taken too, but the search goes on for one with it if that is wanted.
std::string MicFiles::find(const juce::File& folder, std::span<const std::byte> live, bool metal) {
  board_.reset(), air_.reset(), metal_ = false;
  if (!folder.isDirectory())
    return "no microphones to move, there is no folder " + folder.getFullPathName().toStdString();
  constexpr const char* kBoard = "-microphones.bdsmt";
  constexpr const char* kAir = "-microphones-open.bdsmt";
  const std::string where = " in " + folder.getFullPathName().toStdString();
  std::string why = "no microphones to move, no files" + where;
  juce::Array<juce::File> candidates =
      folder.findChildFiles(juce::File::findFiles, false, juce::String("*") + kBoard);
  candidates.sort();  // the same choice on every machine
  for (const juce::File& of_board : candidates) {
    const juce::File of_air =
        of_board.getSiblingFile(of_board.getFileName().upToLastOccurrenceOf(kBoard, false, false) + kAir);
    if (!of_air.existsAsFile()) {
      why = "no microphones to move, " + of_air.getFullPathName().toStdString() + " is missing";
      continue;
    }
    auto board = std::make_unique<juce::MemoryMappedFile>(of_board, juce::MemoryMappedFile::readOnly);
    auto air = std::make_unique<juce::MemoryMappedFile>(of_air, juce::MemoryMappedFile::readOnly);
    const auto misfit = [&](output::MicPulls pulls) {
      return engine::GrandMicrophones::misfit(live, bytes_of(board.get()), bytes_of(air.get()), pulls);
    };
    const char* const wrong = misfit(output::MicPulls::two);
    if (wrong == nullptr) {
      const bool with = misfit(output::MicPulls::three) == nullptr;
      if (found() && !with) continue;  // no better than the one that there is
      board_ = std::move(board), air_ = std::move(air), metal_ = with;
      if (with || !metal) return {};
      continue;
    }
    const std::string_view what = wrong;
    const juce::File& bad = what == "the air's file" ? of_air : of_board;
    why = "no microphones to move, " + (what == "microphones.board" ? "only other soundboards' files" + where
                                                                    : bad.getFullPathName().toStdString() +
                                                                          " cannot be read (" + wrong + ")");
  }
  return found() ? std::string{} : why;
}

}  // namespace bdsm::plugin::piano
