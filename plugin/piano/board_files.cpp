// -- Plugin / Soundboards' files: the search in a folder ----------------------------------------------------
// OBJECT:    BoardBytes' search for a piano's own live table and for its full one, and where a bundle's
//            folders are (board_files.hpp).
// INVARIANT: that header's.
// ENFORCED:  test: as board_files.hpp says.
// SEE:       board_files.hpp (the tables and the folder); full_grand.hpp (misfit()).

#include "board_files.hpp"

#include <locale>
#include <sstream>
#include <string_view>
#include <utility>

#include "bdsm/engine/full_grand.hpp"
#include "bdsm/engine/grand_piano.hpp"

namespace bdsm::plugin::piano {

namespace {

/// "44.1 kHz", "48 kHz": with a point in it, whatever language the host has set.
std::string in_khz(double rate_hz) {
  std::ostringstream text;
  text.imbue(std::locale::classic());
  text << rate_hz / 1000.0 << " kHz";
  return text.str();
}

/// The tables in a folder, in the same order on every machine.
juce::Array<juce::File> tables_in(const juce::File& folder) {
  juce::Array<juce::File> files = folder.findChildFiles(juce::File::findFiles, false, "*.bdsmt");
  files.sort();
  return files;
}

}  // namespace

/// The program's folder and Resources lie side by side in Contents.
juce::File folder_in_bundle(const juce::File& code, const char* name) {
  return code.getParentDirectory().getSiblingFile("Resources").getChildFile(name);
}

/// The other piano's lies there by right, and so do the full boards'. A file that cannot be read is named if
/// there is no better one: a copy may have been cut short. The table is read into memory, as the one that is
/// built in: the full board's pages are many, these are few.
std::string BoardBytes::find_live(const juce::File& folder, PianoModel model) {
  const std::string none = std::string("no soundboard of ") + kGrandNames[static_cast<std::size_t>(model)],
                    where = folder.getFullPathName().toStdString();
  if (!folder.isDirectory()) return none + ", there is no folder " + where;
  std::string why = none + " in " + where;
  for (const juce::File& file : tables_in(folder)) {
    const juce::MemoryMappedFile map(file, juce::MemoryMappedFile::readOnly);
    const std::span<const std::byte> bytes = bytes_of(&map);
    const char* const wrong = engine::GrandPiano::misfit(bytes, model);
    if (wrong == nullptr) {
      set_live({bytes.begin(), bytes.end()});
      return {};
    }
    if (std::string_view(wrong) == "the file")
      why = none + ", " + file.getFullPathName().toStdString() + " cannot be read";
  }
  return why;
}

/// Tables of another kind or for another rate lie there by right, so nobody hears of them. That there are
/// other soundboards' is said if there is no better one, but no file is blamed for it, since the other
/// piano's are among them. One that cannot be read is named, as above. Whether a table brings the metal is
/// asked last: only the right soundboard's matters.
std::string BoardBytes::find_full(const juce::File& folder, double rate_hz, bool metal) {
  drop_full();
  const std::string none = metal ? "no table with it" : "no table of the full one",
                    where = folder.getFullPathName().toStdString();
  if (!folder.isDirectory()) return none + ", there is no folder " + where;
  std::string unread;
  bool others = false;
  for (const juce::File& file : tables_in(folder)) {
    auto map = std::make_shared<const juce::MemoryMappedFile>(file, juce::MemoryMappedFile::readOnly);
    const char* const wrong = engine::FullGrand::misfit(bytes_of(map.get()), live(), rate_hz);
    if (wrong == nullptr) {
      if (engine::FullGrand::brings_metal(bytes_of(map.get())) != metal) continue;
      full_ = std::move(map), full_rate_hz_ = rate_hz, metal_ = metal;
      return {};
    }
    if (const std::string_view what = wrong; what == "mode.freq_hz")
      others = true;
    else if (what != "block.samples" && what != "block.rate_hz")
      unread = file.getFullPathName().toStdString() + " cannot be read (" + wrong + ")";
  }
  if (!unread.empty()) return none + ", " + unread;
  return none + " for " + in_khz(rate_hz) + (others ? ", only other soundboards'" : "") + " in " + where;
}

}  // namespace bdsm::plugin::piano
