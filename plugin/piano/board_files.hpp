#pragma once
// -- Plugin / Soundboards' files: the tables that a piano stands on, and where the plug-in's files lie ------
// OBJECT:    BoardBytes, the tables of one computed soundboard in memory: the small live board's, which it is
//            given or finds in a folder for a piano, and, if the piano is to play on all of it, the full
//            one's, which it finds there too; folder_in_bundle(), where a plug-in's own files are.
// INVARIANT: the two are always of one soundboard, and the full one for the sample rate that was asked for;
//            nothing is copied, written or fetched; bytes stay for as long as anybody holds a BoardBytes with
//            them.
// ENFORCED:  test: test_plugin_boards.cpp ("... what is missing", "... at other sample rates", "... the
//            folders in a bundle") and test_plugin_second.cpp (the other piano's).
// SEE:       grand_piano.hpp (misfit(): whose small board it is); full_grand.hpp (misfit(): whether it and a
//            full one are one soundboard's); tools/bdsmtools/blocks (who makes the full one);
//            piano_plugin.hpp, "The soundboard" (who asks, and when); mic_files.hpp (the microphones', which
//            are found in the same way).
//
// Two tables of one soundboard:
//
//   the small live board's   2 to 4 MB, every mode below 10 kHz (ADR-0012). The piano has its pitch and its
//                            level from it on either board, so it is always there. The one of the grand of
//                            211 cm is built into the plug-in, or a file that the environment names; the
//                            concert grand's lies in the folder
//   the full board's         16 to 25 MB, every mode up to 16 kHz with its numbers for blocks of 32 samples
//                            (ADR-0021). One file for each sample rate with the metal in the bass, and one
//                            without it, in the folder
//
// So little is built in because each soundboard has two full tables for 44.1 and two for 48 kHz, and a build
// would carry them around for whoever never plays on them. A user puts them into a folder. The tools that
// make them name them after the soundboard and the rate, "...-blocks-48k-....bdsmt", but the names are for
// people: which is the right one the tables say themselves. A small board's has a place for each string of
// its piano, and the two grands have not the same strings (GrandPiano::misfit); its modes are the first of
// its full one's (FullGrand::misfit); and a full one has the strings' third direction, and with it the metal,
// or it has not (FullGrand::brings_metal). So the folder may hold the tables of several soundboards, and
// other files too.
//
// Where a folder of files is, the first of these: a test's; the one that the environment names (an absolute
// path); the one in the plug-in's own bundle, if there is one; the user's, beside the settings' file:
//
//                 in the environment        in a bundle and beside the settings
//   soundboards   BDSM_PIANO_BOARD_FILES    Soundboards
//   microphones   BDSM_PIANO_MIC_FILES      Microphones
//
//   the bundle's   BDSM Piano.vst3/Contents/Resources/Soundboards
//   the user's     ~/Library/Application Support/BDSM/Soundboards      (Linux: ~/.config/BDSM/Soundboards)

#include <array>
#include <cstddef>
#include <memory>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include <juce_core/juce_core.h>

#include "bdsm/assemblies/piano_model.hpp"

namespace bdsm::plugin::piano {

/// The pianos as a line for a player has them, in PianoModel's order.
inline constexpr std::array<const char*, kPianoModels> kGrandNames{"the grand of 211 cm",
                                                                   "the grand of 274 cm"};

/// The folder of the soundboards' tables, in the bundle and beside the settings' file.
inline constexpr const char* kBoardFolder = "Soundboards";

/// The folder `name` in the bundle whose program is the file `code`: beside Contents/MacOS/<code>, on Linux
/// Contents/x86_64-linux/<code>, it is Contents/Resources/<name>. It need not be there.
[[nodiscard]] juce::File folder_in_bundle(const juce::File& code, const char* name);

/// The bytes of a mapped file: none for null, or for a file that could not be mapped.
[[nodiscard]] inline std::span<const std::byte> bytes_of(const juce::MemoryMappedFile* map) noexcept {
  if (map == nullptr || map->getData() == nullptr) return {};
  return {static_cast<const std::byte*>(map->getData()), map->getSize()};
}

/// The tables of the soundboard that a piano stands on (the overview); none at first, which is the simplified
/// board. A copy holds the same bytes, so whoever makes a piano from them takes one.
class BoardBytes {
 public:
  /// The small live board's table; empty: none.
  [[nodiscard]] std::span<const std::byte> live() const noexcept {
    return live_ == nullptr ? std::span<const std::byte>{} : std::span<const std::byte>(*live_);
  }
  /// The full board's; empty: the piano doesn't stand on it.
  [[nodiscard]] std::span<const std::byte> full() const noexcept { return bytes_of(full_.get()); }

  /// Another small live board, and no full one.
  void set_live(std::vector<std::byte> bytes) {
    *this = {};
    live_ = std::make_shared<const std::vector<std::byte>>(std::move(bytes));
  }
  /// The small live board's for this piano from the files in `folder`: the first that has a place for each of
  /// its strings. What the log should hear if there is none, and then nothing has changed; nothing if there
  /// is one, and no full one any more. Maps every *.bdsmt there and reads its beginning, and a small board's
  /// to its end: some milliseconds.
  std::string find_live(const juce::File& folder, PianoModel model);
  /// The full board's is there, for this sample rate, and with the metal in the bass or without it.
  [[nodiscard]] bool has_full(double rate_hz, bool metal) const noexcept {
    return full_ != nullptr && full_rate_hz_ == rate_hz && metal_ == metal;
  }
  /// The full board's for this sample rate, with the metal in the bass or without it, from the files in
  /// `folder`: the first that belongs to live(). What the log should hear if there is none: why, and then
  /// full() is empty; nothing if there is one. Maps every *.bdsmt there and reads its beginning, and the
  /// right one to its end: some milliseconds.
  std::string find_full(const juce::File& folder, double rate_hz, bool metal);
  /// Not on the full board.
  void drop_full() noexcept { full_.reset(), full_rate_hz_ = 0.0, metal_ = false; }

 private:
  std::shared_ptr<const std::vector<std::byte>> live_;  ///< null: none
  std::shared_ptr<const juce::MemoryMappedFile> full_;  ///< its file's pages; null: none
  double full_rate_hz_ = 0.0;                           ///< the sample rate that it is for [Hz]
  bool metal_ = false;                                  ///< it brings the metal in the bass
};

}  // namespace bdsm::plugin::piano
