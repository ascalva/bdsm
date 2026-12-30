// -- Plugin / BDSM Piano: what it says of itself, and where JUCE begins -------------------------------------
// OBJECT:    piano_plugin.hpp's functions: what the plug-in is, which piano plays and which soundboard it
//            stands on, how its strings are tuned, the microphones that hear it, and how long it stays awake.
// INVARIANT: piano_plugin.hpp's; the engine is never left with a table or a file that is no longer there.
// ENFORCED:  test: as piano_plugin.hpp says.
// SEE:       engine_processor.hpp (PluginInfo; Processor); thread_settings.hpp (the environment's variables).

#include "piano_plugin.hpp"

#include <cstddef>
#include <limits>
#include <memory>
#include <span>
#include <type_traits>
#include <utility>

#include "mic_place.hpp"
#include "piano_editor.hpp"

#if defined(BDSM_PIANO_HAS_LIVE_BOARD)
#include "bdsm_piano_data.h"
#endif

namespace bdsm::plugin::piano {

namespace {

/// The looks as a state has them, in Style's order.
constexpr std::array<const char*, 2> kStyleNames{"black", "white"};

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

/// The dampers and the felt that the piano is built for, which one it is, its strings, and what it is to
/// stand on.
std::string GrandProcessor::choose_plan() {
  dampers_ = value_of("damper_strength_scale"), felt_ = value_of("una_corda_felt_scale");
  concrete_engine().use_dampers(dampers_);
  concrete_engine().use_una_corda(felt_);
  choose_piano();
  const std::string tuning = choose_tuning(), board = choose_board();
  return tuning + (tuning.empty() || board.empty() ? "" : "; ") + board;
}

// ===========================================================================================================
// The piano, its soundboard, and the microphones' files
// ===========================================================================================================

/// By the parameter and the sample rate.
engine::piano::Soundboard GrandProcessor::wanted_board() {
  using engine::piano::Soundboard;
  if (rate_hz() > kLiveRateHz && !isNonRealtime()) return Soundboard::simplified;
  return static_cast<Soundboard>(juce::roundToInt(value_of("soundboard")));
}

/// The concert grand's table is asked for first, since without it that piano cannot be had: the other one's
/// files stay until it is there.
void GrandProcessor::choose_piano() {
  const auto wanted = static_cast<PianoModel>(juce::roundToInt(value_of("piano")));
  PianoModel plays = wanted;
  BoardBytes its;  // the concert grand's table, if it is not here yet
  no_piano_.clear();
  const bool here = model() == wanted && !board_.live().empty();
  if (wanted == PianoModel::grand_274 && wanted_board() != engine::piano::Soundboard::simplified && !here) {
    no_piano_ = its.find_live(folder_of(kBoardFolder, "_BOARD_FILES", board_folder_), wanted);
    if (!no_piano_.empty()) plays = PianoModel::grand_211;
  }
  if (plays != model()) use_no_files();
  model_ = plays;
  concrete_engine().use_piano(plays);
  if (its.live().empty()) return;
  board_ = std::move(its);
  concrete_engine().use_live_board(board_.live());
}

/// What the piano is to stand on, from the parameters, and who hears it. The live board's table comes first,
/// since the piano has its pitch from it on the full one too; then the microphones' files, without which
/// nobody hears that one; then its own.
std::string GrandProcessor::choose_board() {
  using engine::piano::Soundboard;
  engine::GrandPiano& piano = concrete_engine();
  const Soundboard wanted = wanted_board();
  if (wanted == Soundboard::simplified) {
    use_no_files();
    if (static_cast<Soundboard>(juce::roundToInt(value_of("soundboard"))) != wanted)
      return news(plays("the simplified soundboard: above 48 kHz the others are for renders only"));
    (void)plays("the simplified soundboard");
    told_board_.clear();  // what is asked for needs no word, and what comes after it is news
    return {};
  }
  if (board_.live().empty()) {
    if (std::string why = read_board(); !why.empty()) return news(plays(std::move(why)));
    piano.use_live_board(board_.live());
  }
  const bool metal = wanted == Soundboard::full && value_of("metal") >= 0.5F;
  const std::string no_mics = choose_mics(metal);  // why there are none to move,
  std::string no_full, no_metal;                   // why not the full board, and why not the metal on it
  if (wanted == Soundboard::full && no_mics.empty()) {
    no_full = choose_full(metal, no_metal);
  } else {
    piano.use_full_board({});
    board_.drop_full();
    if (wanted == Soundboard::full) no_full = "and nothing else hears the full one";
  }
  std::string line = board_.full().empty() ? "the live soundboard" : "the full soundboard";
  if (board_.has_full(rate_hz(), true)) line += " with the metal in the bass";
  line += no_mics.empty() ? ", four microphones" : "; " + no_mics;
  if (!no_full.empty()) line += (no_mics.empty() ? "; " : ", ") + no_full;
  if (!board_.full().empty() && !no_metal.empty()) line += "; without the metal in the bass, " + no_metal;
  return news(plays(std::move(line)));
}

/// A pair that is there stays, unless there is one that knows of the metal, now that it is wanted: to the
/// engine another pair is another piano, even with the same numbers.
std::string GrandProcessor::choose_mics(bool metal) {
  if (mic_files_.found() && (!metal || mic_files_.know_metal())) return {};
  MicFiles pair;
  std::string why = pair.find(folder_of(kMicFolder, "_MIC_FILES", mic_folder_), board_.live(), metal);
  if (mic_files_.found() && !pair.know_metal()) return {};
  concrete_engine().use_microphones(pair.board(), pair.air());
  mic_files_ = std::move(pair);
  return why;
}

/// The one with the metal is looked for first. If it cannot be had, a table without it that is there already
/// stays where it is, so that a host that prepares again keeps its piano.
std::string GrandProcessor::choose_full(bool metal, std::string& no_metal) {
  const juce::File folder = folder_of(kBoardFolder, "_BOARD_FILES", board_folder_);
  if (metal) {
    if (board_.has_full(rate_hz(), true)) return {};
    BoardBytes with = board_;
    no_metal = mic_files_.know_metal() ? with.find_full(folder, rate_hz(), true)
                                       : "the microphones' files know nothing of it";
    if (no_metal.empty()) return take_full(std::move(with)), std::string{};
  }
  if (board_.has_full(rate_hz(), false)) return {};
  BoardBytes without = board_;
  std::string none = without.find_full(folder, rate_hz(), false);
  take_full(std::move(without));
  return none;
}

/// The engine lets go of the old one before that goes.
void GrandProcessor::take_full(BoardBytes with) {
  concrete_engine().use_full_board({});
  board_ = std::move(with);
  concrete_engine().use_full_board(board_.full());
}

/// The engine first, which reads them.
void GrandProcessor::use_no_files() {
  bdsm::engine::GrandPiano& piano = concrete_engine();
  piano.use_full_board({});
  piano.use_live_board({});
  piano.use_microphones({}, {});
  board_ = {}, mic_files_ = {};
}

/// Kept for the window.
std::string GrandProcessor::plays(std::string line) {
  if (model() != PianoModel::grand_211 || !no_piano_.empty())
    line = std::string(kGrandNames[static_cast<std::size_t>(model())]) + ", " + line;
  if (!no_piano_.empty()) line += "; " + no_piano_;
  const std::lock_guard<std::mutex> lock(mics_mutex_);
  plays_ = std::move(line);
  return plays_;
}
/// A copy.
std::string GrandProcessor::what_plays() const {
  const std::lock_guard<std::mutex> lock(mics_mutex_);
  return plays_;
}
/// A host may prepare as often as it likes, and mostly nothing has changed.
std::string GrandProcessor::news(std::string line) {
  if (line == told_board_) return {};
  told_board_ = line;
  return line;
}

/// The gravest first, and no more than one: a window has a line for it.
std::string GrandProcessor::think() {
  if (const int longest = longest_.exchange(0, std::memory_order_relaxed); longest > 0) buffer_ = longest;
  const bdsm::engine::GrandPiano& piano = concrete_engine();
  if (!piano.prepared() || isNonRealtime()) return {};
  if (const int has = pool().allowed(), needs = piano.threads_needed(); has < needs)
    return "It needs " + std::to_string(needs) + " threads and has " + std::to_string(has);
  const int shortest = piano.on_full_board() ? kShortestFull : piano.on_live_board() ? kShortestLive : 0;
  if (buffer_ > 0 && buffer_ < shortest)
    return "Buffers of " + std::to_string(buffer_) + " samples are short for it: better " +
           std::to_string(shortest);
  if (!piano.on_full_board()) return {};
  if (value_of("damper_strength_scale") != dampers_)
    return "New dampers are heard after the next change of soundboard";
  if (value_of("una_corda_felt_scale") != felt_)
    return "A new felt is heard after the next change of soundboard";
  return {};
}
/// A copy.
std::string GrandProcessor::advice() const {
  const std::lock_guard<std::mutex> lock(mics_mutex_);
  return advice_;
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
    board_.set_live({from, from + bytes.getSize()});
    return {};
  }
#if defined(BDSM_PIANO_HAS_LIVE_BOARD)
  const auto* const from = reinterpret_cast<const std::byte*>(bdsm_piano_data::live_board_bdsmt);
  board_.set_live({from, from + bdsm_piano_data::live_board_bdsmtSize});
  return {};
#else
  return "no live soundboard is built in, and BDSM_PIANO_LIVE_BOARD names none: the simplified one plays";
#endif
}

/// The bundle's if it has one, else the one beside the settings' file, unless somebody says otherwise. A path
/// that is none finds nothing, which the log then says.
juce::File GrandProcessor::folder_of(const char* name, const char* variable, const juce::File& test) const {
  if (test != juce::File()) return test;
  if (const std::string path = environment(variable);
      !path.empty() && juce::File::isAbsolutePath(to_juce(path)))
    return juce::File(to_juce(path));
  // In a plug-in the "executable" is the plug-in's own program, not the host's.
  const juce::File code = juce::File::getSpecialLocation(juce::File::currentExecutableFile);
  if (const juce::File ours = folder_in_bundle(code, name); ours.isDirectory()) return ours;
  return settings_path().getSiblingFile(name);
}

/// One step back at a time, and each of them first in the tables' tuning: if the project's was to blame,
/// nothing else has to go. What the engine is not to have goes, so that the next prepare looks for it again:
/// a file may have been mended.
std::string GrandProcessor::choose_simpler_plan() {
  if (std::string line = put_tuning_by(); !line.empty()) return line;
  if (board_.live().empty()) return {};
  told_board_.clear();  // the log hears what comes next, whatever it has heard before
  if (board_.has_full(rate_hz(), true)) {
    BoardBytes without = board_;
    const std::string none =
        without.find_full(folder_of(kBoardFolder, "_BOARD_FILES", board_folder_), rate_hz(), false);
    if (none.empty()) {
      take_full(std::move(without));
      return plays("the full soundboard, four microphones; its table with the metal in the bass is refused");
    }
  }
  if (!board_.full().empty()) {
    concrete_engine().use_full_board({});
    board_.drop_full();
    return plays("the live soundboard, four microphones; the full one's table is refused");
  }
  if (mic_files_.found()) {
    concrete_engine().use_microphones({}, {});
    mic_files_ = {};
    return plays("the live soundboard; its microphones are refused, there are two that stand still");
  }
  concrete_engine().use_live_board({});
  board_ = {};
  return plays("the live soundboard's table is refused, the simplified one plays");
}

// ===========================================================================================================
// The tuning
// ===========================================================================================================

namespace {

/// A tuning as the engine takes it: null for that of the strings' tables.
const PianoTuning* for_engine(const Tuned& tuned) { return tuned.tuning ? &*tuned.tuning : nullptr; }
/// Why the strings are in their tables' tuning: "the" for the log, which has a name before it, "The" for the
/// window.
std::string not_had(const char* the, const std::string& fault) {
  return std::string(the) + " project's tuning cannot be had, the strings keep their usual one: " + fault;
}

}  // namespace

/// The prepare does what the maker may still be at.
std::string GrandProcessor::choose_tuning() {
  const std::lock_guard<std::mutex> lock(tuning_mutex_);
  maker_.forget();
  loaded_ = false;
  if (rate_hz() > 0.0) look_at_hz_ = rate_hz();
  tuned_ = tuned_as(tuning_, rate_hz(), model()), put_by_.reset();
  concrete_engine().use_tuning(for_engine(tuned_));
  if (std::exchange(told_, tuned_.fault) == tuned_.fault || tuned_.fault.empty()) return {};
  return not_had("the", tuned_.fault);
}

/// The log hears it at every prepare that ends so, together with the board, which may have gone a step back
/// before.
std::string GrandProcessor::put_tuning_by() {
  const std::string board = what_plays();
  const std::lock_guard<std::mutex> lock(tuning_mutex_);
  std::string line;
  if (tuned_.tuning) {
    put_by_ = std::exchange(tuned_, Tuned{});
    tuned_.fault = "the piano cannot be built in it";
    line = not_had("the", tuned_.fault) + "; " + board;
  } else if (put_by_) {
    tuned_ = std::move(*put_by_), put_by_.reset();
  }
  concrete_engine().use_tuning(for_engine(tuned_));
  return line;
}

/// Looked at first, which takes a millisecond, and for nobody to wait for; and once more if a prepare has
/// brought the other piano meanwhile.
std::string GrandProcessor::set_tuning(const TuningSetup& setup) {
  const PianoModel strings = model();
  Tuned tuned = tuned_as(setup, look_at_hz_, strings);
  if (!tuned.fault.empty()) return tuned.fault;
  const std::lock_guard<std::mutex> lock(tuning_mutex_);
  if (strings != model()) tuned = tuned_as(setup, look_at_hz_, model());
  if (!tuned.fault.empty()) return tuned.fault;
  if (setup == tuning_ && !maker_.failed()) return {};  // after a failure the same wish means: once more
  tuning_ = setup, tuned_ = std::move(tuned), loaded_ = false;
  maker_.make(for_engine(tuned_));
  return {};
}

/// Not for the maker: a render may follow at once, and has to have it from its first block on. The change
/// that is under way, if one is, would bring another one.
bool GrandProcessor::wants_prepare() {
  const std::lock_guard<std::mutex> lock(tuning_mutex_);
  const bdsm::engine::GrandPiano& piano = concrete_engine();
  return loaded_ && (piano.is_asked() || !piano.has_tuning(for_engine(tuned_)));
}

/// A copy.
TuningSetup GrandProcessor::tuning() const {
  const std::lock_guard<std::mutex> lock(tuning_mutex_);
  return tuning_;
}
/// Likewise.
std::array<double, PianoSpec::kKeys> GrandProcessor::cents() const {
  const std::lock_guard<std::mutex> lock(tuning_mutex_);
  return tuned_.cents;
}
/// The news before what stays.
std::string GrandProcessor::tuning_says() const {
  if (maker_.busy()) return "The strings are being tuned. What rings goes on until they are";
  if (maker_.failed())
    return maker_.no_memory() ? "There is no memory for a second piano: the strings stay as they were"
                              : "The piano cannot be built in this tuning: the strings stay as they were";
  const std::lock_guard<std::mutex> lock(tuning_mutex_);
  if (tuned_.fault.empty()) return tuned_.note;
  return not_had("The", tuned_.fault);
}

// ===========================================================================================================
// On the audio thread
// ===========================================================================================================

/// After the block and not before it: a piano that sleeps when the transport starts wakes here, where it has
/// just slept through a block and left it all its time, and has every thread in the next one. (With a note in
/// the very block in which the transport starts it woke by that note.) The host answers from what it has
/// handed over with this block. The sample rate is the engine's: JUCE's getSampleRate() is 0 in a host that
/// prepares the plug-in without telling JUCE of it.
void GrandProcessor::on_block_end(int samples) noexcept {
  const double rate_hz = engine().sample_rate_hz();
  const juce::AudioPlayHead* const host = getPlayHead();
  const auto at = host != nullptr ? host->getPosition() : juce::Optional<juce::AudioPlayHead::PositionInfo>();
  const bool runs = at.hasValue() && at->getIsPlaying();
  // Once its threads have come after a prepare, the piano wakes as if a transport ran for a moment.
  const bool alone = played_s_ < kThreadsS;
  const bool is_new = played_s_ < 2.0 * kThreadsS;
  if (is_new) played_s_ += samples / rate_hz;
  const bool for_ever = !alone && (runs || is_new);
  concrete_engine().linger_for(isNonRealtime() ? 0.0
                               : for_ever      ? std::numeric_limits<double>::infinity()
                                               : kLingerS);
  if (samples > longest_.load(std::memory_order_relaxed)) longest_.store(samples, std::memory_order_relaxed);
  partials_.after_block(
      samples, rate_hz, [this] { return pool().used(); }, [this] { concrete_engine().finish(); },
      [this](int key, std::span<double> to) { (void)concrete_engine().partial_energies(key, to); });
}

// ===========================================================================================================
// The microphones, and what a window asks
// ===========================================================================================================

/// On a real-time thread nothing is made: the filters are those of the last prepare or of the helpers, and
/// the next look starts the helpers again if they had to go.
void GrandProcessor::engine_comes(bool ordinary) {
  played_s_ = 0.0;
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
  std::string advice = think();
  {
    const std::lock_guard<std::mutex> lock(mics_mutex_);
    advice_ = std::move(advice);
  }
  bdsm::engine::GrandPiano& piano = concrete_engine();
  if (piano.microphones() != nullptr && !helpers_.running()) helpers_.start(*piano.microphones());
  // A wish that has failed is not tried again: it would fail twice a second.
  const std::lock_guard<std::mutex> lock(tuning_mutex_);
  if (piano.prepared() && !maker_.busy() && !maker_.failed() && !piano.has_tuning(for_engine(tuned_)))
    maker_.make(for_engine(tuned_));
}

/// The engine keeps them whether it has microphones or not, and forgets places that are overtaken.
void GrandProcessor::give_mics() {
  engine::MicRig rig;
  {
    const std::lock_guard<std::mutex> lock(mics_mutex_);
    rig = mics_.at(model()).rig, mics_wait_ = false;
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

/// The engine's answer, if there is one. Without microphones that play there is none, and a hand that points
/// near the picture's horizon means a place hundreds of meters away.
output::Vec3 GrandProcessor::allowed(output::Vec3 place) {
  place = within(place, engine::plan_of(model()));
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
    is->plan = engine::plan_of(model());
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

/// A copy, for that piano.
MicSetup GrandProcessor::mics() const {
  const std::lock_guard<std::mutex> lock(mics_mutex_);
  return mics_.at(model());
}

/// Always all of it (mic_setup.hpp, tuning_setup.hpp), and the microphones as a hand has left them, whichever
/// piano plays.
void GrandProcessor::add_to_state(juce::DynamicObject& state) const {
  {
    const std::lock_guard<std::mutex> lock(mics_mutex_);
    state.setProperty("microphones", to_state(mics_));
  }
  state.setProperty("tuning", to_state(tuning()));
  const juce::DynamicObject::Ptr window = new juce::DynamicObject();
  window->setProperty("look", kStyleNames[static_cast<std::size_t>(style())]);
  state.setProperty("window", juce::var(window.get()));
}

/// A state from before there were microphones means the usual ones, and one from before there was a tuning
/// that of the strings' tables. The tuning is not the maker's then: the instance is prepared again
/// (wants_prepare).
void GrandProcessor::take_from_state(const juce::DynamicObject& state) {
  set_mics(from_state(state.getProperty("microphones")));
  {
    const TuningSetup setup = tuning_from_state(state.getProperty("tuning"));
    Tuned tuned = tuned_as(setup, look_at_hz_, model());
    const std::lock_guard<std::mutex> lock(tuning_mutex_);
    tuning_ = setup, tuned_ = std::move(tuned), loaded_ = true;
    maker_.forget();
  }
  const juce::String look = state.getProperty("window").getProperty("look", {}).toString();
  set_style(look == kStyleNames[1] || look == "paper" ? Style::white : Style::black);
}

}  // namespace bdsm::plugin::piano

/// Where every plug-in format and the stand-alone app begin: JUCE's one entry, which hands over the instance.
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() {
  return new bdsm::plugin::piano::PianoProcessor(bdsm::plugin::piano::info());
}
