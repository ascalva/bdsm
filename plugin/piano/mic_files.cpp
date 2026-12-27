// -- Plugin / Microphones' files: the search in a folder ----------------------------------------------------
// OBJECT:    MicFiles::find, and where a bundle's folder is (mic_files.hpp).
// INVARIANT: that header's.
// ENFORCED:  test: as mic_files.hpp says.
// SEE:       mic_files.hpp (the names and the folder); grand_microphones.hpp (misfit()).

#include "mic_files.hpp"

#include <utility>

#include "bdsm/engine/grand_microphones.hpp"

namespace bdsm::plugin::piano {

/// The program's folder and Resources lie side by side in Contents.
juce::File mic_folder_in_bundle(const juce::File& code) {
  return code.getParentDirectory().getSiblingFile("Resources").getChildFile(kMicFolder);
}

/// Every file whose name ends as a board's does, with the air's file beside it; the first pair that says it
/// was made for this soundboard. A pair for another one is no fault, and nobody hears of it unless there is
/// no other.
std::string MicFiles::find(const juce::File& folder, std::span<const std::byte> live) {
  board_.reset(), air_.reset();
  if (!folder.isDirectory())
    return "no microphones to move, there is no folder " + folder.getFullPathName().toStdString();
  constexpr const char* kBoard = "-microphones.bdsmt";
  constexpr const char* kAir = "-microphones-open.bdsmt";
  std::string why = "no microphones to move, no files in " + folder.getFullPathName().toStdString();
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
    const char* const wrong = engine::GrandMicrophones::misfit(live, bytes(board.get()), bytes(air.get()));
    if (wrong == nullptr) {
      board_ = std::move(board), air_ = std::move(air);
      return {};
    }
    why = "no microphones to move, " + of_board.getFullPathName().toStdString() +
          " does not belong to this soundboard (" + wrong + ")";
  }
  return why;
}

}  // namespace bdsm::plugin::piano
