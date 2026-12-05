#include "engine_processor.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <utility>

#include "pm/rt/denormal.hpp"

namespace pm::plugin {
namespace {

using pm::engine::ParamKind;
using pm::engine::ParamSpec;

template <class T>
T* offset(T* p, int k) noexcept {
  return p != nullptr ? p + k : nullptr;
}

/// The value a state holds for `spec`: a number (or a bool) sanitized like the engine does,
/// anything else its default.
float state_value(const juce::var& v, const ParamSpec& spec) {
  if (v.isInt() || v.isInt64() || v.isDouble() || v.isBool()) {
    const auto d = static_cast<double>(v);
    if (std::isfinite(d)) return pm::engine::sanitize(spec, static_cast<float>(d));
  }
  return spec.def;
}

juce::var empty_object() { return {new juce::DynamicObject()}; }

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

juce::AudioProcessor::BusesProperties EngineProcessor::buses_for(const PluginInfo& plugin_info) {
  auto buses = BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true);
  if (plugin_info.sidechain) buses = buses.withInput("Sidechain", juce::AudioChannelSet::stereo(), false);
  return buses;
}

EngineProcessor::EngineProcessor(pm::engine::Engine& engine_ref, const PluginInfo& plugin_info)
    : juce::AudioProcessor(buses_for(plugin_info)),
      engine_(engine_ref),
      info_(plugin_info),
      meta_(empty_object()) {
  const std::span<const ParamSpec> table = engine_.params();
  host_params_.reserve(table.size());
  for (std::size_t i = 0; i < table.size(); ++i) {
    const ParamSpec& spec = table[i];
    if (!pm::engine::exposed(spec)) continue;  // reserved: no host parameter yet
    HostParam h;
    h.spec = &spec;
    h.index = static_cast<int>(i);
    h.sent = spec.def;
    const juce::ParameterID id{to_juce(spec.id), spec.version};
    const juce::String name = to_juce(spec.name);
    const juce::String unit = to_juce(spec.unit);
    switch (spec.kind) {
      case ParamKind::continuous: {
        auto p = std::make_unique<juce::AudioParameterFloat>(
            id, name, host_range(spec), spec.def, juce::AudioParameterFloatAttributes{}.withLabel(unit));
        h.as_float = p.get();
        h.param = p.get();
        addParameter(p.release());
        break;
      }
      case ParamKind::toggle: {
        auto p = std::make_unique<juce::AudioParameterBool>(
            id, name, spec.def >= 0.5F, juce::AudioParameterBoolAttributes{}.withLabel(unit));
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
            juce::AudioParameterChoiceAttributes{}.withLabel(unit));
        h.as_choice = p.get();
        h.param = p.get();
        addParameter(p.release());
        break;
      }
    }
    host_params_.push_back(h);
  }
}

const juce::String EngineProcessor::getName() const { return JucePlugin_Name; }

float EngineProcessor::plain_value(const HostParam& h) noexcept {
  if (h.as_float != nullptr) return h.as_float->get();
  if (h.as_bool != nullptr) return h.as_bool->get() ? 1.0F : 0.0F;
  return static_cast<float>(h.as_choice->getIndex());
}

void EngineProcessor::prepareToPlay(double sample_rate_hz, int max_block) {
  // The host's values first, so that prepare() hands them to the instrument and nothing
  // ramps from the defaults in the first block.
  for (HostParam& h : host_params_) {
    h.sent = plain_value(h);
    engine_.set_param(h.index, h.sent, 0);
  }
  // On failure the engine renders silence until a prepare succeeds (engine.hpp).
  static_cast<void>(engine_.prepare(sample_rate_hz, std::max(max_block, 0)));
}

void EngineProcessor::reset() { engine_.reset(); }

bool EngineProcessor::isBusesLayoutSupported(const BusesLayout& layout) const {
  if (layout.outputBuses.size() != 1 || layout.getMainOutputChannelSet() != juce::AudioChannelSet::stereo()) {
    return false;
  }
  if (!info_.sidechain) return layout.inputBuses.isEmpty();
  if (layout.inputBuses.size() != 1) return false;
  const juce::AudioChannelSet& sidechain = layout.inputBuses.getReference(0);
  return sidechain.isDisabled() || sidechain == juce::AudioChannelSet::stereo();
}

void EngineProcessor::push_changed_params() noexcept {
  for (HostParam& h : host_params_) {
    const float v = plain_value(h);
    if (v != h.sent && engine_.set_param(h.index, v, 0)) h.sent = v;
  }
}

void EngineProcessor::render(const Channels& io, int from, int to) noexcept {
  engine_.process(offset(io.in_l, from), offset(io.in_r, from), offset(io.out_l, from),
                  offset(io.out_r, from), to - from);
}

void EngineProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
  const pm::DenormalGuard denormals;
  const int n = buffer.getNumSamples();
  const int channels = buffer.getNumChannels();
  // Input bus 0 is the sidechain, the only input bus; output bus 0 is the stereo output. The
  // buffer is in place: the sidechain's channels are the output's.
  const int inputs = info_.sidechain ? std::min(getTotalNumInputChannels(), channels) : 0;
  const int outputs = std::min(getTotalNumOutputChannels(), channels);
  Channels io;
  if (inputs > 0) io.in_l = buffer.getReadPointer(0);
  if (inputs > 1) io.in_r = buffer.getReadPointer(1);
  if (outputs > 0) io.out_l = buffer.getWritePointer(0);
  if (outputs > 1) io.out_r = buffer.getWritePointer(1);
  for (int c = 2; c < channels; ++c) buffer.clear(c, 0, n);  // nothing renders these

  push_changed_params();
  // MidiBuffer is in time order. When the engine's queue is full (engine.hpp:
  // kMaxEventsPerBlock), render up to this message first, which empties the queue.
  int start = 0;
  for (const juce::MidiMessageMetadata m : midi) {
    const int pos = std::clamp(m.samplePosition, 0, n);
    if (engine_.queued_events() >= pm::engine::Engine::kMaxEventsPerBlock) {
      render(io, start, pos);
      start = pos;
    }
    engine_.push_midi(m.data, m.numBytes, pos - start);  // SysEx and malformed: refused
  }
  render(io, start, n);
}

void EngineProcessor::processBlockBypassed(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
  // An instrument bypassed is silent, but it still follows MIDI and parameters, so no note
  // hangs and nothing jumps when the bypass ends. (JUCE's default would pass the sidechain
  // through to the output.)
  processBlock(buffer, midi);
  buffer.clear();
}

juce::AudioProcessorEditor* EngineProcessor::createEditor() {
  return new juce::GenericAudioProcessorEditor(*this);
}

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
  return juce::JSON::toString(juce::var(root.get()),
                              juce::JSON::FormatOptions{}.withSpacing(juce::JSON::Spacing::multiLine));
}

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
  return true;
}

void EngineProcessor::getStateInformation(juce::MemoryBlock& dest) {
  const juce::String json = state_json();
  dest.replaceAll(json.toRawUTF8(), json.getNumBytesAsUTF8());
}

void EngineProcessor::setStateInformation(const void* data, int size) {
  if (data == nullptr || size <= 0) return;
  // A state that does not load leaves the plugin as it was.
  static_cast<void>(load_state_json(juce::String::fromUTF8(static_cast<const char*>(data), size)));
}

juce::RangedAudioParameter* EngineProcessor::host_param(std::string_view id) const noexcept {
  for (const HostParam& h : host_params_) {
    if (h.spec->id == id) return h.param;
  }
  return nullptr;
}

}  // namespace pm::plugin
