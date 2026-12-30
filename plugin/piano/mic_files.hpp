#pragma once
// -- Plugin / Microphones' files: which two belong to a soundboard, and where they lie ----------------------
// OBJECT:    MicFiles, the two files from which the movable microphones of one live soundboard are made,
//            found in a folder and mapped into memory.
// INVARIANT: files that were made for another soundboard are never taken; nothing is copied, written or
//            fetched; a pair that has been found stays mapped as long as its MicFiles lives.
// ENFORCED:  test: test_plugin_mics.cpp ("... a host hears them", "... files that cannot be had").
// SEE:       grand_microphones.hpp (misfit(): whether two files belong to a soundboard);
//            tools/bdsmtools/mics/make.py (who makes them); piano_plugin.hpp (who asks, and when);
//            board_files.hpp (the soundboards' files, and the rest about the folders).
//
// Two files, 1.0 GB together for the grand of 211 cm and 1.8 GB for the concert grand: how the soundboard
// answers to its bridges, and how the air round the piano with its open lid carries that to any place. The
// tool that makes them names them after the board's table:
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
// The folder is called Microphones, and where it is board_files.hpp says: the one that BDSM_PIANO_MIC_FILES
// names, else the bundle's, else the user's.
//
// With the metal in the bass the strings also pull along themselves, and the board's file needs patterns for
// that. The newer pairs have them (1.4 GB for the smaller grand, 2.5 for the other) and serve with the metal
// and without. An older pair serves only without.
//
// The build leaves the bundle without them. Whoever hands one over may put them in, and then signs it again,
// since a signature covers them. Such a bundle is all there is to copy, and it works in any host: files among
// the user's documents would not, because macOS lets a program read there only if the user has said yes.

#include <cstddef>
#include <memory>
#include <span>
#include <string>

#include <juce_core/juce_core.h>

#include "board_files.hpp"

namespace bdsm::plugin::piano {

/// The folder's name, in the bundle and beside the settings' file.
inline constexpr const char* kMicFolder = "Microphones";

/// The two files of one soundboard's microphones, mapped; or nothing.
class MicFiles {
 public:
  /// Nothing.
  MicFiles() = default;

  /// Looks in `folder` for the pair that was made for the soundboard whose table is `live`; if there are
  /// several and it is for a piano with the metal in the bass, for one that knows of it. What the log should
  /// hear if there is none: why; empty if there is one, which this object then holds. If there is none it
  /// holds nothing. Reads every candidate's beginning: some ten milliseconds each.
  std::string find(const juce::File& folder, std::span<const std::byte> live, bool metal);
  /// There is a pair.
  [[nodiscard]] bool found() const noexcept { return board_ != nullptr && air_ != nullptr; }
  /// And it knows of the metal in the bass.
  [[nodiscard]] bool know_metal() const noexcept { return found() && metal_; }
  /// The board's file; empty: none.
  [[nodiscard]] std::span<const std::byte> board() const noexcept { return bytes_of(board_.get()); }
  /// The air's.
  [[nodiscard]] std::span<const std::byte> air() const noexcept { return bytes_of(air_.get()); }

 private:
  std::unique_ptr<juce::MemoryMappedFile> board_, air_;  ///< their files' pages: both or neither
  bool metal_ = false;                                   ///< know_metal()
};

}  // namespace bdsm::plugin::piano
