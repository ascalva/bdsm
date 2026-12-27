#pragma once
// -- Plugin / Microphones' files: which two belong to a soundboard, and where they lie ----------------------
// OBJECT:    MicFiles, the two files from which the movable microphones of one live soundboard are made,
//            found in a folder and mapped into memory.
// INVARIANT: files that were made for another soundboard are never taken; nothing is copied, written or
//            fetched; a pair that has been found stays mapped as long as its MicFiles lives.
// ENFORCED:  test: test_plugin_mics.cpp ("... a host hears them", "... files that cannot be had").
// SEE:       grand_microphones.hpp (misfit(): whether two files belong to a soundboard);
//            tools/bdsmtools/mics/make.py (who makes them); piano_plugin.hpp (who asks, and when).
//
// Two files, 890 MB together: how the soundboard answers to its bridges, and how the air round the piano with
// its open lid carries that to any place. The tool that makes them names them after the board's table:
//
//   <table>-microphones.bdsmt         the board's
//   <table>-microphones-open.bdsmt    the air's, for the lid on its long stick
//
// A user puts them into a folder. The names are for people: which pair is the right one the files say
// themselves, since each has the fingerprint of the table that it was made from. So the folder may hold pairs
// for several soundboards, and whoever renames a file breaks nothing.
//
// Mapped, not read. The system brings in the pages that are used and shares them between all instances and
// all programs that map the same file. The first microphone reads some 400 MB, from the disk if nobody has
// used them lately.
//
// Where the folder is, the first of these: a test's; BDSM_PIANO_MIC_FILES in the environment (an absolute
// path); the one in the plug-in's own bundle, if there is one; the user's:
//
//   the bundle's   BDSM Piano.vst3/Contents/Resources/Microphones
//   the user's     ~/Library/Application Support/BDSM/Microphones      (Linux: ~/.config/BDSM/Microphones)
//
// The build leaves the bundle without them. Whoever hands one over may put them in, and then signs it again,
// since a signature covers them. Such a bundle is all there is to copy, and it works in any host: files among
// the user's documents would not, because macOS lets a program read there only if the user has said yes.

#include <cstddef>
#include <memory>
#include <span>
#include <string>

#include <juce_core/juce_core.h>

namespace bdsm::plugin::piano {

/// The folder's name, in the bundle and beside the settings' file.
inline constexpr const char* kMicFolder = "Microphones";

/// The folder of that name in the bundle whose program is the file `code`: beside Contents/MacOS/<code>, on
/// Linux Contents/x86_64-linux/<code>, it is Contents/Resources/Microphones. It need not be there.
[[nodiscard]] juce::File mic_folder_in_bundle(const juce::File& code);

/// The two files of one soundboard's microphones, mapped; or nothing.
class MicFiles {
 public:
  /// Nothing.
  MicFiles() = default;

  /// Looks in `folder` for the pair that was made for the soundboard whose table is `live`. What the log
  /// should hear if there is none: why; empty if there is one, which this object then holds. If there is
  /// none it holds nothing. Reads every candidate's beginning: some ten milliseconds each.
  std::string find(const juce::File& folder, std::span<const std::byte> live);
  /// There is a pair.
  [[nodiscard]] bool found() const noexcept { return board_ != nullptr && air_ != nullptr; }
  /// The board's file; empty: none.
  [[nodiscard]] std::span<const std::byte> board() const noexcept { return bytes(board_.get()); }
  /// The air's.
  [[nodiscard]] std::span<const std::byte> air() const noexcept { return bytes(air_.get()); }

 private:
  using Map = std::unique_ptr<juce::MemoryMappedFile>;  ///< a file's pages; null: none
  /// The bytes of a map.
  static std::span<const std::byte> bytes(const juce::MemoryMappedFile* map) noexcept {
    if (map == nullptr || map->getData() == nullptr) return {};
    return {static_cast<const std::byte*>(map->getData()), map->getSize()};
  }

  Map board_, air_;  ///< both or neither
};

}  // namespace bdsm::plugin::piano
