#pragma once
// Helpers for the plugin-layer tests: a PM Piano processor made through JUCE's entry point,
// host parameters set and read as plain values, and buffer peaks.

#include <algorithm>
#include <cmath>
#include <memory>
#include <string_view>

#include <catch2/catch_test_macros.hpp>
#include <juce_audio_processors/juce_audio_processors.h>

#include "engine_processor.hpp"
#include "piano_plugin.hpp"

namespace pm::plugin::test {

/// A PM Piano processor from createPluginFilter(), as a host gets it.
inline std::unique_ptr<EngineProcessor> make_piano() {
  std::unique_ptr<juce::AudioProcessor> p(createPluginFilter());
  auto* engine_processor = dynamic_cast<EngineProcessor*>(p.get());
  REQUIRE(engine_processor != nullptr);
  static_cast<void>(p.release());
  return std::unique_ptr<EngineProcessor>(engine_processor);
}

/// The host parameter for `id`; fails the test if there is none.
inline juce::RangedAudioParameter& param(const EngineProcessor& p, std::string_view id) {
  juce::RangedAudioParameter* h = p.host_param(id);
  REQUIRE(h != nullptr);
  return *h;
}

/// Sets a host parameter to a plain value, as a host or the generic editor does.
inline void set_plain(juce::RangedAudioParameter& h, float value) {
  h.setValueNotifyingHost(h.convertTo0to1(value));
}

/// The plain value a host parameter holds, exactly: the value the processor hands to the
/// engine. (convertFrom0to1(getValue()) need not give it back: in float arithmetic the two
/// conversions are not inverses.)
inline float plain(const juce::RangedAudioParameter& h) {
  if (const auto* f = dynamic_cast<const juce::AudioParameterFloat*>(&h)) return f->get();
  if (const auto* b = dynamic_cast<const juce::AudioParameterBool*>(&h)) return b->get() ? 1.0F : 0.0F;
  const auto* c = dynamic_cast<const juce::AudioParameterChoice*>(&h);
  REQUIRE(c != nullptr);
  return static_cast<float>(c->getIndex());
}

/// Largest |sample| of channel `ch` in [from, to).
inline float peak(const juce::AudioBuffer<float>& b, int ch, int from, int to) {
  float m = 0.0F;
  const float* x = b.getReadPointer(ch);
  for (int i = from; i < to; ++i) m = std::max(m, std::fabs(x[i]));
  return m;
}

inline float peak(const juce::AudioBuffer<float>& b) {
  float m = 0.0F;
  for (int ch = 0; ch < b.getNumChannels(); ++ch) m = std::max(m, peak(b, ch, 0, b.getNumSamples()));
  return m;
}

}  // namespace pm::plugin::test
