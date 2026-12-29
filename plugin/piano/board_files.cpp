// -- Plugin / Soundboards' files: the search in a folder ----------------------------------------------------
// OBJECT:    BoardBytes::find_full, and where a bundle's folders are (board_files.hpp).
// INVARIANT: that header's.
// ENFORCED:  test: as board_files.hpp says.
// SEE:       board_files.hpp (the tables and the folder); full_grand.hpp (misfit()).

#include "board_files.hpp"

#include <locale>
#include <sstream>
#include <string_view>
#include <utility>

#include "bdsm/engine/full_grand.hpp"

namespace bdsm::plugin::piano {

namespace {

/// "44.1 kHz", "48 kHz": with a point in it, whatever language the host has set.
std::string in_khz(double rate_hz) {
  std::ostringstream text;
  text.imbue(std::locale::classic());
  text << rate_hz / 1000.0 << " kHz";
  return text.str();
}

}  // namespace

/// The program's folder and Resources lie side by side in Contents.
juce::File folder_in_bundle(const juce::File& code, const char* name) {
  return code.getParentDirectory().getSiblingFile("Resources").getChildFile(name);
}

/// Tables of another kind or for another rate lie there by right, so nobody hears of them; of one that is
/// broken or another soundboard's, if there is no better one.
std::string BoardBytes::find_full(const juce::File& folder, double rate_hz) {
  drop_full();
  const std::string where = folder.getFullPathName().toStdString();
  if (!folder.isDirectory()) return "no table of the full one, there is no folder " + where;
  std::string why = "no table of the full one for " + in_khz(rate_hz) + " in " + where;
  juce::Array<juce::File> candidates = folder.findChildFiles(juce::File::findFiles, false, "*.bdsmt");
  candidates.sort();  // the same choice on every machine
  for (const juce::File& file : candidates) {
    auto map = std::make_shared<const juce::MemoryMappedFile>(file, juce::MemoryMappedFile::readOnly);
    const char* const wrong = engine::FullGrand::misfit(bytes_of(map.get()), live(), rate_hz);
    if (wrong == nullptr) {
      full_ = std::move(map), full_rate_hz_ = rate_hz;
      return {};
    }
    if (const std::string_view what = wrong; what != "block.samples" && what != "block.rate_hz")
      why = "no table of the full one, " + file.getFullPathName().toStdString() +
            " does not belong to this soundboard (" + wrong + ")";
  }
  return why;
}

}  // namespace bdsm::plugin::piano
