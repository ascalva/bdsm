// -- Plugin / BDSM Piano: what it says of itself, and where JUCE begins -------------------------------------
// OBJECT:    piano_plugin.hpp's functions: what the plug-in is, which soundboard its piano stands on, and the
//            microphones that hear it.
// INVARIANT: piano_plugin.hpp's; the engine is never left with a table or a file that is no longer there.
// ENFORCED:  test: as piano_plugin.hpp says.
// SEE:       engine_processor.hpp (PluginInfo; Processor); thread_settings.hpp (the environment's variables).

#include "piano_plugin.hpp"

#include <limits>
#include <type_traits>
#include <utility>

#include "piano_editor.hpp"

#if defined(BDSM_PIANO_HAS_LIVE_BOARD)
#include "bdsm_piano_data.h"
#endif

namespace bdsm::plugin::piano {

namespace {

/// The looks as a state has them, in Style's order.
constexpr std::array<const char*, 2> kStyleNames{"blueprint", "paper"};

}  // namespace

/// One for all instances. Its tail depends on which engine it was built with.
const PluginInfo& info() noexcept {
  // A piano rings on for as long as the pedal lets it, a minute and more in the bass, and then falls asleep
  // and costs nothing: no host needs to cut it off. A sine of the stub's is over 50 ms after its release.
  constexpr double kTailS =
      std::is_same_v<PianoEngine, bdsm::engine::GrandPiano> ? std::numeric_limits<double>::infinity() : 0.0;
  // The microphones' own, by the channels that a host counts them as.
  static constexpr std::array<const char*, engine::kMicOutputs - 1> kFurther{"Output 3-4", "Output 5-6",
                                                                             "Output 7-8", "Output 9-10"};
  static constexpr PluginInfo kInfo{.state_schema = kStateSchema,
                                    .scene = kScene,
                                    .sidechain = true,
                                    .further_outputs = kFurther,
                                    .tail_s = kTailS,
                                    .environment = "BDSM_PIANO"};
  return kInfo;
}

/// The dampers that the piano is built for; what it is to stand on, from the parameter; then who hears it.
std::string GrandProcessor::choose_plan() {
  bdsm::engine::GrandPiano& piano = concrete_engine();
  piano.use_dampers(value_of("damper_strength_scale"));
  if (value_of("soundboard") < 0.5F) {
    piano.use_live_board({});
    piano.use_microphones({}, {});
    board_ = {}, mic_files_ = {};
    (void)plays("the simplified soundboard");
    return {};
  }
  if (mic_files_.found()) return {};  // it has everything
  const bool new_board = board_.empty();
  if (new_board) {
    if (std::string why = read_board(); !why.empty()) return plays(std::move(why));
    piano.use_live_board(board_);
  }
  const std::string missing = mic_files_.find(mic_folder(), board_);
  piano.use_microphones(mic_files_.board(), mic_files_.air());
  if (missing.empty()) return plays("the live soundboard, four microphones");
  const std::string said = plays("the live soundboard; " + missing);
  return new_board ? said : "";  // the second time the log doesn't want to hear it
}

/// Kept for the window.
std::string GrandProcessor::plays(std::string line) {
  const std::lock_guard<std::mutex> lock(mics_mutex_);
  plays_ = std::move(line);
  return plays_;
}
/// A copy.
std::string GrandProcessor::what_plays() const {
  const std::lock_guard<std::mutex> lock(mics_mutex_);
  return plays_;
}

/// The table that a test names goes before the environment's, and that one before the one built in.
std::string GrandProcessor::read_board() {
  juce::File file = board_file_;
  if (const std::string path = environment("_LIVE_BOARD"); file == juce::File() && !path.empty()) {
    if (!juce::File::isAbsolutePath(to_juce(path)))
      return "BDSM_PIANO_LIVE_BOARD is no absolute path: the simplified soundboard plays";
    file = juce::File(to_juce(path));
  }
  if (file != juce::File()) {
    juce::MemoryBlock bytes;
    if (!file.loadFileAsData(bytes) || bytes.isEmpty())
      return "the live soundboard's table cannot be read, the simplified one plays: " +
             file.getFullPathName().toStdString();
    const auto* const from = static_cast<const std::byte*>(bytes.getData());
    board_.assign(from, from + bytes.getSize());
    return {};
  }
#if defined(BDSM_PIANO_HAS_LIVE_BOARD)
  const auto* const from = reinterpret_cast<const std::byte*>(bdsm_piano_data::live_board_bdsmt);
  board_.assign(from, from + bdsm_piano_data::live_board_bdsmtSize);
  return {};
#else
  return "no live soundboard is built in, and BDSM_PIANO_LIVE_BOARD names none: the simplified one plays";
#endif
}

/// Beside the settings' file, unless somebody says otherwise. A path that is none finds nothing, which the
/// log then says.
juce::File GrandProcessor::mic_folder() const {
  if (mic_folder_ != juce::File()) return mic_folder_;
  if (const std::string path = environment("_MIC_FILES");
      !path.empty() && juce::File::isAbsolutePath(to_juce(path)))
    return juce::File(to_juce(path));
#if defined(BDSM_PIANO_MIC_DIR)
  if (const juce::File built_in(BDSM_PIANO_MIC_DIR); built_in.isDirectory()) return built_in;
#endif
  return settings_path().getSiblingFile(kMicFolder);
}

/// One step back at a time. What the engine is not to have goes, so that the next prepare looks for it again:
/// a file may have been mended.
std::string GrandProcessor::choose_simpler_plan() {
  if (board_.empty()) return {};
  if (mic_files_.found()) {
    concrete_engine().use_microphones({}, {});
    mic_files_ = {};
    return plays("the live soundboard; its microphones are refused, there are two that stand still");
  }
  concrete_engine().use_live_board({});
  board_ = {};
  return plays("the live soundboard's table is refused, the simplified one plays");
}

/// On a real-time thread nothing is made: the filters are those of the last prepare or of the helpers, and
/// the next look starts the helpers again if they had to go.
void GrandProcessor::engine_comes(bool ordinary) {
  give_mics();
  bdsm::engine::GrandMicrophones* const there = concrete_engine().microphones();
  if (there == nullptr || !ordinary) return;
  (void)there->settle();  // without the memory for it the helpers make them, and the first notes miss them
  helpers_.start(*there);
}

/// By the message thread, twice a second or more.
void GrandProcessor::on_look() {
  bool waits = false;
  {
    const std::lock_guard<std::mutex> lock(mics_mutex_);
    waits = mics_wait_;
  }
  if (waits) give_mics();
  bdsm::engine::GrandMicrophones* const there = concrete_engine().microphones();
  if (there != nullptr && !helpers_.running()) helpers_.start(*there);
}

/// The engine keeps them whether it has microphones or not, and forgets places that are overtaken.
void GrandProcessor::give_mics() {
  engine::MicRig rig;
  {
    const std::lock_guard<std::mutex> lock(mics_mutex_);
    rig = mics_.rig, mics_wait_ = false;
  }
  concrete_engine().set_mic_rig(rig);
  helpers_.wake();
}

/// A prepare that is under way may have read the last ones already: so they wait, until somebody has given
/// them.
void GrandProcessor::set_mics(const MicSetup& setup) {
  {
    const std::lock_guard<std::mutex> lock(mics_mutex_);
    mics_ = setup, mics_wait_ = true;
  }
  (void)between_prepares([this] { give_mics(); });
}

/// Not while a prepare may be building other ones.
bool GrandProcessor::has_mics() {
  bool there = false;
  (void)between_prepares([&] { there = concrete_engine().microphones() != nullptr; });
  return there;
}

/// The engine says each thing once, so it is kept here for a window that opens later.
std::optional<output::MicHeard> GrandProcessor::heard(int mic) {
  std::optional<output::MicHeard> now;
  (void)between_prepares([&] {
    bdsm::engine::GrandMicrophones* const there = concrete_engine().microphones();
    if (there == nullptr) return;
    std::optional<output::MicHeard>& last = heard_[static_cast<std::size_t>(mic)];
    if (output::MicHeard news; there->shown(mic, news)) last = news;
    now = last;
  });
  return now;
}

/// The engine's answer, if there is one.
output::Vec3 GrandProcessor::allowed(output::Vec3 place) {
  (void)between_prepares([&] {
    if (const bdsm::engine::GrandMicrophones* const there = concrete_engine().microphones(); there != nullptr)
      place = there->allowed(place);
  });
  return place;
}

/// Copied out of the board's file, which may go with the next prepare.
std::optional<BoardShape> GrandProcessor::shape() {
  std::optional<BoardShape> is;
  (void)between_prepares([&] {
    is.emplace();
    const bdsm::engine::GrandMicrophones* const there = concrete_engine().microphones();
    if (there == nullptr) return;
    is->plan = there->plan();
    const TableArray corner = there->outline_m();
    is->outline.reserve(corner.rows);
    for (std::size_t i = 0; i < corner.rows; ++i)
      is->outline.emplace_back(corner.number(i, 0), corner.number(i, 1));
  });
  return is;
}

/// JUCE owns it.
juce::AudioProcessorEditor* GrandProcessor::createEditor() { return new PianoEditor(*this); }

/// A copy.
MicSetup GrandProcessor::mics() const {
  const std::lock_guard<std::mutex> lock(mics_mutex_);
  return mics_;
}

/// Always all of it (mic_setup.hpp).
void GrandProcessor::add_to_state(juce::DynamicObject& state) const {
  state.setProperty("microphones", to_state(mics()));
  const juce::DynamicObject::Ptr window = new juce::DynamicObject();
  window->setProperty("look", kStyleNames[static_cast<std::size_t>(style())]);
  state.setProperty("window", juce::var(window.get()));
}

/// A state from before there were microphones means the usual ones.
void GrandProcessor::take_from_state(const juce::DynamicObject& state) {
  set_mics(from_state(state.getProperty("microphones")));
  const juce::String look = state.getProperty("window").getProperty("look", {}).toString();
  set_style(look == kStyleNames[1] ? Style::paper : Style::blueprint);
}

}  // namespace bdsm::plugin::piano

/// Where every plug-in format and the stand-alone app begin: JUCE's one entry, which hands over the instance.
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() {
  return new bdsm::plugin::piano::PianoProcessor(bdsm::plugin::piano::info());
}
