// -- Plugin / Engine processor: the host's calls turned into the engine's -----------------------------------
// OBJECT:    engine_processor.hpp's functions: the host parameters made from the engine's table, with ranges
//            that hold their defaults exactly; prepare, release and the thread settings; processBlock(), a
//            block's parameters, MIDI and samples; the timer's watch over the threads; and the state.
// INVARIANT: engine_processor.hpp's. render() is the one place that calls the engine for samples, and it asks
//            the pool each time how many participants the call may have. Whatever takes the engine apart does
//            it with the timer's lock in hand and the gate closed, in this order.
// ENFORCED:  test: as engine_processor.hpp says.
// SEE:       engine_processor.hpp (what goes where, whose thread is whose); worker_pool.hpp (the threads).

#include "engine_processor.hpp"

#include <algorithm>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <tuple>
#include <utility>

#include "bdsm/pools/thread_class.hpp"
#include "bdsm/rt/denormal.hpp"

namespace bdsm::plugin {
namespace {

using bdsm::engine::ParamKind;
using bdsm::engine::ParamSpec;

/// The value a state holds for `spec`: a number (or a bool) sanitized like the engine does; for anything
/// else, or nothing, what the table says of a project without it: mostly the default.
float state_value(const juce::var& v, const ParamSpec& spec) {
  if (v.isInt() || v.isInt64() || v.isDouble() || v.isBool()) {
    const auto d = static_cast<double>(v);
    if (std::isfinite(d)) return bdsm::engine::sanitize(spec, static_cast<float>(d));
  }
  return bdsm::engine::when_absent(spec);
}

/// A JSON object with nothing in it.
juce::var empty_object() { return {new juce::DynamicObject()}; }

/// The timer's rates: until a caller has been seen, and after (engine_processor.hpp's overview).
constexpr int kSeekingHz = 50;
constexpr int kWatchingHz = 2;

/// A function of this binary's, for its address: the pool reads the binary's pages at a prepare.
void in_this_binary() {}

/// Up while it lives.
class Flag {
 public:
  /// Up from now on.
  explicit Flag(std::atomic<bool>& flag) noexcept : flag_(flag) { flag_ = true; }
  /// And down.
  ~Flag() { flag_ = false; }
  Flag(const Flag&) = delete;
  Flag& operator=(const Flag&) = delete;

 private:
  std::atomic<bool>& flag_;  ///< it
};

/// The host range of a continuous entry: JUCE's linear or skewed mapping, made to hold the
/// default exactly. In float arithmetic JUCE's two conversions are not inverses, so the
/// default (which JUCE stores as given) could be a value no normalized value maps to: a
/// host's reset to default, or a state holding the default, left touch_gamma at 0.99999994
/// and 0 dB at 8.9e-7 dB. So the default's own normalized value maps back to the default.
/// With a step, the legal values are a grid through the default computed in double, so that
/// round values (-9 dB) are on it too; JUCE's snapping, start + interval * k in float, may
/// be contracted to an FMA and miss them (-9 dB became -8.99999905 dB on arm64).
juce::NormalisableRange<float> host_range(const ParamSpec& spec) {
  juce::NormalisableRange<float> mapping(spec.min, spec.max);
  if (spec.skew_centre != 0.0F) mapping.setSkewForCentre(spec.skew_centre);
  const float def = spec.def;
  const float def_n = mapping.convertTo0to1(def);
  juce::NormalisableRange<float>::ValueRemapFunction snap;
  if (spec.step > 0.0F) {
    snap = [def_d = static_cast<double>(def), step = static_cast<double>(spec.step)](float start, float end,
                                                                                     float v) {
      const double k = std::round((static_cast<double>(v) - def_d) / step);
      return std::clamp(static_cast<float>(def_d + (k * step)), start, end);  // k * step is exact
    };
  }
  juce::NormalisableRange<float> range(
      spec.min, spec.max,
      [mapping, def, def_n](float, float, float n) { return n == def_n ? def : mapping.convertFrom0to1(n); },
      [mapping, def, def_n](float, float, float v) { return v == def ? def_n : mapping.convertTo0to1(v); },
      std::move(snap));
  range.interval = spec.step;  // still read for the slider's steps and the text's decimals
  return range;
}

/// How the host writes a value of an entry without a step: with as many decimal places as its range calls
/// for. Left to itself JUCE writes seven of them, and half a pedal is "0.5000000".
std::function<juce::String(float, int)> text_of(const ParamSpec& spec) {
  const float range = spec.max - spec.min;
  const int places = range >= 20.0F ? 1 : range >= 1.5F ? 2 : 3;
  return [places](float v, int longest) {
    const juce::String text(v, places);
    return longest > 0 ? text.substring(0, longest) : text;
  };
}

/// The normalized value whose plain value is exactly `v`, or, when the parameter cannot hold
/// `v`, the one whose plain value is nearest. In float arithmetic convertTo0to1() and
/// convertFrom0to1() are not inverses, so convertTo0to1(v) may miss `v` by a step.
float normalized_for(const juce::RangedAudioParameter& p, float v) {
  const float guess = p.convertTo0to1(v);
  if (p.convertFrom0to1(guess) == v) return guess;
  // convertFrom0to1() does not decrease, and non-negative floats are ordered like their bit
  // patterns: bisect the patterns of [0, 1] for the first one mapping to v or above, then
  // take the nearest around it (a few patterns either side, in case rounding makes the
  // mapping wobble).
  const auto one = std::bit_cast<std::uint32_t>(1.0F);
  std::uint32_t lo = 0;
  std::uint32_t hi = one;
  while (lo < hi) {
    const std::uint32_t mid = lo + ((hi - lo) / 2U);
    if (p.convertFrom0to1(std::bit_cast<float>(mid)) < v) {
      lo = mid + 1U;
    } else {
      hi = mid;
    }
  }
  constexpr std::uint32_t kWindow = 4;
  float best = guess;
  float best_error = std::fabs(p.convertFrom0to1(guess) - v);
  for (std::uint32_t b = lo > kWindow ? lo - kWindow : 0U; b <= std::min(lo + kWindow, one); ++b) {
    const float n = std::bit_cast<float>(b);
    const float error = std::fabs(p.convertFrom0to1(n) - v);
    if (error < best_error) {
      best = n;
      best_error = error;
    }
  }
  return best;
}

}  // namespace

/// Everything but the main output is declared and off: a host turns it on.
juce::AudioProcessor::BusesProperties EngineProcessor::buses_for(const PluginInfo& plugin_info) {
  jassert(plugin_info.further_outputs.size() <= bdsm::engine::kMostFurther);
  auto buses = BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true);
  for (const char* const name : plugin_info.further_outputs)
    buses = buses.withOutput(name, juce::AudioChannelSet::stereo(), false);
  if (plugin_info.sidechain) buses = buses.withInput("Sidechain", juce::AudioChannelSet::stereo(), false);
  return buses;
}

/// A host parameter for each exposed entry of the engine's table, in its order; JUCE owns them.
EngineProcessor::EngineProcessor(bdsm::engine::Engine& engine_ref, PluginPool& pool_ref,
                                 const PluginInfo& plugin_info)
    : juce::AudioProcessor(buses_for(plugin_info)),
      engine_(engine_ref),
      pool_(pool_ref),
      info_(plugin_info),
      meta_(empty_object()) {
  pool_.set_format(juce::AudioProcessor::getWrapperTypeDescription(wrapperType));
  const std::span<const ParamSpec> table = engine_.params();
  host_params_.reserve(table.size());
  for (std::size_t i = 0; i < table.size(); ++i) {
    const ParamSpec& spec = table[i];
    if (!bdsm::engine::exposed(spec)) continue;  // reserved: no host parameter yet
    HostParam h;
    h.spec = &spec;
    h.index = static_cast<int>(i);
    h.sent = spec.def;
    const juce::ParameterID id{to_juce(spec.id), spec.version};
    const juce::String name = to_juce(spec.name);
    const juce::String unit = to_juce(spec.unit);
    switch (spec.kind) {
      case ParamKind::continuous: {
        auto attributes =
            juce::AudioParameterFloatAttributes{}.withLabel(unit).withAutomatable(!spec.plan_time);
        if (spec.step <= 0.0F) attributes = attributes.withStringFromValueFunction(text_of(spec));
        auto p =
            std::make_unique<juce::AudioParameterFloat>(id, name, host_range(spec), spec.def, attributes);
        h.as_float = p.get();
        h.param = p.get();
        addParameter(p.release());
        break;
      }
      case ParamKind::toggle: {
        auto p = std::make_unique<juce::AudioParameterBool>(
            id, name, spec.def >= 0.5F,
            juce::AudioParameterBoolAttributes{}.withLabel(unit).withAutomatable(!spec.plan_time));
        h.as_bool = p.get();
        h.param = p.get();
        addParameter(p.release());
        break;
      }
      case ParamKind::choice: {
        juce::StringArray labels;
        for (const std::string_view c : spec.choices) labels.add(to_juce(c));
        auto p = std::make_unique<juce::AudioParameterChoice>(
            id, name, labels, static_cast<int>(spec.def),
            juce::AudioParameterChoiceAttributes{}.withLabel(unit).withAutomatable(!spec.plan_time));
        h.as_choice = p.get();
        h.param = p.get();
        addParameter(p.release());
        break;
      }
    }
    host_params_.push_back(h);
  }
}

/// Stopped under its lock: no callback runs any more, and none begins.
void EngineProcessor::end_watch() {
  const std::lock_guard<std::recursive_mutex> lock(watch_->mutex);  // after a callback that runs
  watch_->stopTimer();
  watch_->owner = nullptr;
}

/// The timer itself may have to be deleted on the message thread, where one more callback may be about to
/// begin. (If JUCE has no message thread there is none, the call is refused, and the timer goes here.)
EngineProcessor::~EngineProcessor() {
  end_watch();
  if (!juce::MessageManager::existsAndIsCurrentThread()) {
    juce::MessageManager::callAsync([last = std::move(watch_)] {});
  }
}

/// JUCE's macro of the target's name.
const juce::String EngineProcessor::getName() const { return JucePlugin_Name; }

/// By the parameter's kind: JUCE keeps each in a type of its own.
float EngineProcessor::plain_value(const HostParam& h) noexcept {
  if (h.as_float != nullptr) return h.as_float->get();
  if (h.as_bool != nullptr) return h.as_bool->get() ? 1.0F : 0.0F;
  return static_cast<float>(h.as_choice->getIndex());
}

/// What the engine is to be built from; then the pool goes through its six steps (worker_pool.hpp), of which
/// reading the settings and preparing the engine are ours; and again, with less, while the engine refuses.
void EngineProcessor::prepareToPlay(double sample_rate_hz, int max_block) {
  const std::lock_guard<std::recursive_mutex> lock(watch_->mutex);  // after another prepare, if there is one
  const Flag preparing(preparing_);
  const BlockGate::Closed no_blocks(gate_);  // after the one that is inside
  hand_.forget(), keys_.clear();             // the engine lets go of all of them
  rate_hz_ = sample_rate_hz;
  max_block_ = max_block;
  // The host's values first, so that prepare() hands them to the instrument and nothing
  // ramps from the defaults in the first block.
  for (HostParam& h : host_params_) {
    h.sent = plain_value(h);
    engine_.set_param(h.index, h.sent, 0);
  }
  // On a real-time thread the plan stays as it was, and the next look of the timer sees that it is old. It
  // stays for a rate that no engine takes, too, which no other plan would mend: the engine then keeps what it
  // has, and may read on in what the plan before has given it (the piano's microphones in their files).
  const bool may_choose =
      !pools::own_class_is(pools::ThreadClass::realtime) && bdsm::engine::Engine::takes_rate(sample_rate_hz);
  if (may_choose || sample_rate_hz != engine_.sample_rate_hz()) engine_goes();
  std::string plan;  // what the log hears of the choice
  if (may_choose) {
    for (HostParam& h : host_params_) h.planned = h.sent;
    plan = choose_plan();
  }
  juce::String text;
  bool live = false;
  const auto prepare = [&] {
    PrepareInfo now;
    now.sample_rate_hz = sample_rate_hz;
    now.max_block = std::max(max_block, 0);
    now.offline = isNonRealtime();
    now.ahead = engine_.threads_ahead();
    now.needed = engine_.threads_needed();
    now.best = engine_.threads_best();
    now.image = reinterpret_cast<const void*>(&in_this_binary);
    now.name = JucePlugin_Name;
    return pool_.prepare(
        now,
        [&] {
          // Before they are read: a change in between is seen later.
          text = settings_path().loadFileAsString();
          ThreadSettings settings = read_settings();
          live = settings.live;
          return settings;
        },
        [&](auto* pool, auto* ahead) {  // to run on, by their own type; null: the calling thread alone
          // On failure the engine renders silence until a prepare succeeds (engine.hpp).
          if (engine_.prepare(sample_rate_hz, now.max_block, pool, ahead) != Status::ok) return false;
          return pool == nullptr || bind_engine(*pool, ahead) == Status::ok;
        });
  };
  bool full = prepare();
  while (may_choose && !engine_.prepared()) {
    const std::string simpler = choose_simpler_plan();
    if (simpler.empty()) break;
    full = prepare();
    plan = engine_.prepared() ? simpler : "";  // else it was not the plan that the engine refused
  }
  // Nobody waits for a render, so its memory may go when the system wants it. On a real-time thread it stays
  // in whose hands it was, as the plan does.
  if (may_choose) engine_.keep_memory(isNonRealtime() ? nullptr : &pool_.memory_keeper());
  engine_comes(may_choose);
  if (!full) return;  // on a real-time thread: starting a timer wakes the timers' own thread
  if (!plan.empty()) juce::Logger::writeToLog(juce::String(JucePlugin_Name) + ": " + juce::String(plan));
  live_ = live;
  seen_text_ = text;
  odd_text_.reset();
  watch_->startTimerHz(kSeekingHz);
}

/// The timer first: its callback asks the pool. The lock as long as the pool's threads stop, since a thread
/// of the plug-in's own may be binding jobs to them.
void EngineProcessor::releaseResources() {
  const std::lock_guard<std::recursive_mutex> lock(watch_->mutex);
  const BlockGate::Closed no_blocks(gate_);
  watch_->stopTimer();
  rate_hz_ = 0.0;
  pool_.release();
  engine_.keep_memory(nullptr);
}

// ===========================================================================================================
// The threads: settings, watch and workgroups
// ===========================================================================================================

/// The folder and the name that this file's header gives.
juce::PropertiesFile::Options EngineProcessor::settings_options() {
  juce::PropertiesFile::Options o;
  o.applicationName = JucePlugin_Name;
  o.filenameSuffix = ".settings";
  o.osxLibrarySubFolder = "Application Support";
  o.ignoreCaseOfKeyNames = true;
  o.storageFormat = juce::PropertiesFile::storeAsXML;
#if JUCE_LINUX
  o.folderName = juce::String(".config/") + kSettingsFolder;
#else
  o.folderName = kSettingsFolder;
#endif
  return o;
}

/// A test's file, if one is set.
juce::File EngineProcessor::settings_path() const {
  return settings_file_.value_or(settings_options().getDefaultFile());
}

/// By the plug-in's prefix; a plug-in without one reads none.
std::string EngineProcessor::environment(const char* what) const {
  if (info_.environment.empty()) return {};
  return juce::SystemStats::getEnvironmentVariable(to_juce(info_.environment) + what, {}).toStdString();
}

/// Both sources to resolve(), and a complaint for a file that cannot be read or an entry nobody knows.
ThreadSettings EngineProcessor::read_settings() const {
  juce::PropertiesFile::Options options = settings_options();
  options.doNotSave = true;  // the user's file: read, whatever happens here
  const juce::File path = settings_path();
  juce::PropertiesFile file(path, options);
  const auto entry = [&file](const char* name) { return file.getValue(name).toStdString(); };
  ThreadSettings settings = resolve(
      {environment("_THREADS"), environment("_THREADS_READ"), environment("_TEST_POOL"),
       environment("_POOL_REPORT")},
      {entry("threads"), entry("threads_read"), entry("test_pool"), entry("pool_report")}, info_.environment);
  if (!file.isValidFile()) {
    settings.complain("the settings cannot be read: " + path.getFullPathName().toStdString());
  }
  for (const juce::String& name : file.getAllProperties().getAllKeys()) {
    if (name.equalsIgnoreCase("threads") || name.equalsIgnoreCase("threads_read") ||
        name.equalsIgnoreCase("test_pool") || name.equalsIgnoreCase("pool_report")) {
      continue;
    }
    settings.complain("the settings have an entry nobody reads: \"" + name.toStdString() + "\"");
  }
  return settings;
}

/// Nothing happens unless the file's text has changed. A file that cannot be read is looked at once more
/// before the log hears of it, since somebody may be writing it.
std::string EngineProcessor::look_at_settings() {
  const juce::uint32 now = juce::Time::getMillisecondCounter();
  if (!live_ || now - looked_ms_ < look_ms_) return {};
  looked_ms_ = now;
  const juce::File path = settings_path();
  const juce::String text = path.loadFileAsString();
  if (text == seen_text_) return {};
  juce::PropertiesFile::Options options = settings_options();
  options.doNotSave = true;
  const juce::PropertiesFile file(path, options);
  if (!file.isValidFile()) {
    if (std::exchange(odd_text_, text) != text) return {};  // it may be half written: once more, then
    seen_text_ = text;
    return "the settings cannot be read: " + path.getFullPathName().toStdString();
  }
  odd_text_.reset();
  seen_text_ = text;
  const ThreadSettings settings =
      resolve({environment("_THREADS"), {}, {}, {}}, {file.getValue("threads").toStdString(), {}, {}, {}},
              info_.environment);
  pool_.prefer(settings.threads);
  return settings.complaint;
}

/// The lock is held for the whole callback, so the instance cannot go in the middle of it. It is only tried:
/// whoever holds it prepares the instance, stops it or lets go of it, and may take seconds, for which the
/// message thread should not wait.
void EngineProcessor::Watch::timerCallback() {
  const std::unique_lock<std::recursive_mutex> lock(mutex, std::try_to_lock);
  if (lock.owns_lock() && owner != nullptr && isTimerRunning()) owner->watch();
}

/// 0 while it is stopped.
int EngineProcessor::watch_period_ms() const noexcept {
  return watch_->isTimerRunning() ? watch_->getTimerInterval() : 0;
}

/// watch(), for whoever does not hold the lock.
bool EngineProcessor::watch_threads() {
  const std::lock_guard<std::recursive_mutex> lock(watch_->mutex);
  return watch();
}

/// The pool's look at the caller, the settings', and a line in the log if either has news. Once a caller has
/// been seen the timer goes at its slow rate.
bool EngineProcessor::watch() {
  const bool seen = pool_.poll();
  if (seen && watch_->isTimerRunning() && watch_->getTimerInterval() < 1000 / kWatchingHz) {
    watch_->startTimerHz(kWatchingHz);
  }
  const std::string look = look_at_settings();
  const PoolReport now = pool_.report();
  std::string line = news(told_, now);
  if (now.prepares != told_.prepares) {
    if (const std::string odd = pool_.complaint(); !odd.empty()) line += (line.empty() ? "" : "; ") + odd;
  }
  if (!look.empty()) line += (line.empty() ? "" : "; ") + look;
  told_ = now;
  if (!line.empty()) juce::Logger::writeToLog(juce::String(JucePlugin_Name) + ": " + juce::String(line));
  renew_plan();
  on_look();
  return seen;
}

/// By the host's present values, which it may have set from any thread. The gate is closed here already, and
/// for no longer than a moment: the message thread, or a host that loads a project, should not stand still
/// because of a block that does not end. prepareToPlay() then finds nobody inside.
void EngineProcessor::renew_plan() {
  if (pools::own_class_is(pools::ThreadClass::realtime)) return;  // the timer will see it
  const std::lock_guard<std::recursive_mutex> lock(watch_->mutex);
  if (!bdsm::engine::Engine::takes_rate(rate_hz_)) return;  // released, or refused whatever the plan
  const bool changed = std::any_of(host_params_.begin(), host_params_.end(), [](const HostParam& h) {
    return h.spec->plan_time && plain_value(h) != h.planned;
  });
  if (!changed && !wants_prepare()) return;
  const BlockGate::Closed no_blocks(gate_, std::chrono::milliseconds(kMomentMs));
  if (no_blocks) prepareToPlay(rate_hz_, max_block_);
}

/// Into the pool's ring: it may come on the audio thread.
void EngineProcessor::audioWorkgroupContextChanged([[maybe_unused]] const juce::AudioWorkgroup& workgroup) {
#if defined(__APPLE__)
  pool_.push(workgroup);
#endif
}

/// The engine's, which lets go of every key. JUCE's wrappers call it on the host's thread without their lock,
/// and so perhaps while the timer prepares the instance, or while a thread of the plug-in's own exchanges
/// something in it.
void EngineProcessor::reset() {
  const BlockGate::Visit visit(gate_);
  if (!visit) return;
  engine_.reset();
  keys_.clear();
}

/// Every other layout is refused, so that processBlock() has only these to know.
bool EngineProcessor::isBusesLayoutSupported(const BusesLayout& layout) const {
  const juce::AudioChannelSet stereo = juce::AudioChannelSet::stereo();
  const auto off_or_stereo = [&](const juce::AudioChannelSet& set) {
    return set.isDisabled() || set == stereo;
  };
  const juce::Array<juce::AudioChannelSet>& outputs = layout.outputBuses;
  const juce::Array<juce::AudioChannelSet>& inputs = layout.inputBuses;
  return outputs.size() == 1 + static_cast<int>(info_.further_outputs.size()) &&
         outputs.getReference(0) == stereo && std::all_of(outputs.begin(), outputs.end(), off_or_stereo) &&
         inputs.size() == (info_.sidechain ? 1 : 0) &&
         std::all_of(inputs.begin(), inputs.end(), off_or_stereo);
}

/// A change that finds the queue full is tried again with the next block.
void EngineProcessor::push_changed_params() noexcept {
  for (HostParam& h : host_params_) {
    const float v = plain_value(h);
    if (v != h.sent && engine_.set_param(h.index, v, 0)) h.sent = v;
  }
}

/// They always fit: the engine's queue has room for four times as many as can wait here, and the parameters
/// before them are few.
void EngineProcessor::push_hand_notes() noexcept {
  static_assert(HandNotes::kRoom <= bdsm::engine::Engine::kMaxEventsPerBlock / 4);
  hand_.take([] { return juce::Time::getMillisecondCounter(); },
             [this](const HandMessage& m) {
               constexpr int kBytes = static_cast<int>(std::tuple_size_v<HandMessage>);
               engine_.push_midi(m.data(), kBytes, 0);
               keys_.hear(m.data(), kBytes);
             });
}

/// The counts of both groups before, what the blocks saw after it.
void EngineProcessor::render(const bdsm::engine::BlockBuffers& io, int from, int to) noexcept {
  const PluginPool::Choice choice = pool_.next();
  engine_.set_participants(choice.count, choice.rule);
  engine_.set_participants_ahead(choice.ahead);
  engine_.process(io.from(from), to - from);
  pool_.done(engine_.opened_blocks(), engine_.opened_blocks_ahead());
}

/// A block has the channels of all buses that are on, one bus behind the other, and its inputs in the same
/// channels as its outputs: input bus 0, the only one, is the sidechain, output bus 0 the main output.
bdsm::engine::BlockBuffers EngineProcessor::buffers_in(juce::AudioBuffer<float>& block) const noexcept {
  const int channels = block.getNumChannels();
  const int inputs = info_.sidechain ? std::min(getTotalNumInputChannels(), channels) : 0;
  const int outputs = std::min(getTotalNumOutputChannels(), channels);
  bdsm::engine::BlockBuffers io;
  if (inputs > 0) io.in_l = block.getReadPointer(0);
  if (inputs > 1) io.in_r = block.getReadPointer(1);
  if (outputs > 0) io.out_l = block.getWritePointer(0);
  if (outputs > 1) io.out_r = block.getWritePointer(1);
  for (std::size_t j = 0; j < info_.further_outputs.size(); ++j) {
    const int bus = 1 + static_cast<int>(j);
    if (getChannelCountOfBus(false, bus) != 2) continue;  // off
    const int first = getChannelIndexInProcessBlockBuffer(false, bus, 0);
    if (first + 1 < outputs) io.further[j] = {block.getWritePointer(first), block.getWritePointer(first + 1)};
  }
  return io;
}

/// One call of render(), or more if the engine's queue fills up with events. Silence, and not a word to the
/// pool, while the gate is closed.
void EngineProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
  const BlockGate::Visit visit(gate_);  // before anything else, and it goes as the last
  if (!visit) {
    buffer.clear();
    return;
  }
  const int n = buffer.getNumSamples();
  pool_.begin_block(n, isNonRealtime());  // before the rest: it takes the time the host called
  const bdsm::DenormalGuard denormals;
  const bdsm::engine::BlockBuffers io = buffers_in(buffer);
  for (int c = 2; c < buffer.getNumChannels(); ++c) buffer.clear(c, 0, n);  // some that nothing renders

  push_changed_params();
  push_hand_notes();
  // MidiBuffer is in time order. When the engine's queue is full (engine.hpp:
  // kMaxEventsPerBlock), render up to this message first, which empties the queue.
  int start = 0;
  for (const juce::MidiMessageMetadata m : midi) {
    const int pos = std::clamp(m.samplePosition, 0, n);
    if (engine_.queued_events() >= bdsm::engine::Engine::kMaxEventsPerBlock) {
      render(io, start, pos);
      start = pos;
    }
    engine_.push_midi(m.data, m.numBytes, pos - start);  // SysEx and malformed: refused
    keys_.hear(m.data, m.numBytes);
  }
  render(io, start, n);
  on_block_end(n);
  pool_.end_block();  // last: it takes the time the block took
}

/// The whole block is played, for the instrument's state, and thrown away.
void EngineProcessor::processBlockBypassed(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
  // An instrument bypassed is silent, but it still follows MIDI and parameters, so no note
  // hangs and nothing jumps when the bypass ends. (JUCE's default would pass the sidechain
  // through to the output.)
  processBlock(buffer, midi);
  buffer.clear();
}

/// JUCE owns what it is given.
juce::AudioProcessorEditor* EngineProcessor::createEditor() {
  return new juce::GenericAudioProcessorEditor(*this);
}

/// The host parameters' values by their IDs, with the schema, the scene and the last state's "meta", and what
/// the plug-in adds.
juce::String EngineProcessor::state_json() const {
  const juce::DynamicObject::Ptr params = new juce::DynamicObject();
  for (const HostParam& h : host_params_) {
    params->setProperty(juce::Identifier(to_juce(h.spec->id)), static_cast<double>(plain_value(h)));
  }
  const juce::DynamicObject::Ptr root = new juce::DynamicObject();
  root->setProperty("schema", to_juce(info_.state_schema));
  root->setProperty("scene", to_juce(info_.scene));
  root->setProperty("params", juce::var(params.get()));
  {
    const std::lock_guard<std::mutex> lock(meta_mutex_);
    root->setProperty("meta", meta_.clone());
  }
  add_to_state(*root);
  // With as many digits as tell a double from its neighbors: with JUCE's usual 15, 0.7 may come back as one
  // of those.
  return juce::JSON::toString(
      juce::var(root.get()),
      juce::JSON::FormatOptions{}.withSpacing(juce::JSON::Spacing::multiLine).withMaxDecimalPlaces(17));
}

/// Everything is read before anything is set.
bool EngineProcessor::load_state_json(const juce::String& json) {
  juce::var root;
  if (juce::JSON::parse(json, root).failed()) return false;
  juce::DynamicObject* const state = root.getDynamicObject();
  if (state == nullptr) return false;
  if (!migrate_state(*state, info_.state_schema, info_.migrations)) return false;
  // getDynamicObject(), not isObject(): a JSON array is an "object" var too.
  const juce::var params = state->getProperty("params");
  if (!params.isVoid() && params.getDynamicObject() == nullptr) return false;

  // Every value first, so that a rejected state changes nothing.
  std::vector<float> values(host_params_.size());
  for (std::size_t i = 0; i < host_params_.size(); ++i) {
    const ParamSpec& spec = *host_params_[i].spec;
    values[i] = state_value(params.getProperty(juce::Identifier(to_juce(spec.id)), {}), spec);
  }
  const juce::var meta = state->getProperty("meta");
  {
    const std::lock_guard<std::mutex> lock(meta_mutex_);
    meta_ = meta.getDynamicObject() != nullptr ? meta.clone() : empty_object();
  }
  for (std::size_t i = 0; i < host_params_.size(); ++i) {
    const HostParam& h = host_params_[i];
    // Left alone when it holds the value already: loading a state twice, or a new instance's
    // own state, changes nothing.
    if (plain_value(h) == values[i]) continue;
    h.param->setValueNotifyingHost(normalized_for(*h.param, values[i]));
  }
  take_from_state(*state);
  renew_plan();
  return true;
}

/// The text in UTF-8, without a zero at its end.
void EngineProcessor::getStateInformation(juce::MemoryBlock& dest) {
  const juce::String json = state_json();
  dest.replaceAll(json.toRawUTF8(), json.getNumBytesAsUTF8());
}

/// Hosts also hand over empty blocks: those are passed over.
void EngineProcessor::setStateInformation(const void* data, int size) {
  if (data == nullptr || size <= 0) return;
  // A state that does not load leaves the plugin as it was.
  static_cast<void>(load_state_json(juce::String::fromUTF8(static_cast<const char*>(data), size)));
}

/// By the same search as host_param().
float EngineProcessor::value_of(std::string_view id) const noexcept {
  for (const HostParam& h : host_params_) {
    if (h.spec->id == id) return plain_value(h);
  }
  return 0.0F;
}

/// A search through some twenty entries.
juce::RangedAudioParameter* EngineProcessor::host_param(std::string_view id) const noexcept {
  for (const HostParam& h : host_params_) {
    if (h.spec->id == id) return h.param;
  }
  return nullptr;
}

}  // namespace bdsm::plugin
