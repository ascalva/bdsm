#pragma once
// -- Tests / Plug-in helpers: a BDSM Piano as a host gets it, its settings, its parameters and its buffers --
// OBJECT:    what the plug-in layer's tests share: make_piano, a processor made through JUCE's entry point;
//            SettingsFile, a thread settings file of the test's own; Log and Environment, what the log is
//            told and what the environment says while a test runs; param, set_plain and plain, host
//            parameters as plain values; child, a window's control by its words; and peak, the largest
//            sample of a buffer.
// INVARIANT: no test reads or writes the settings of whoever runs it: a processor from make_piano() looks for
//            them in a file that is not there, until the test gives it one; what a test changes in the logger
//            or the environment is as it was when the test ends.
// ENFORCED:  structural (make_piano is the tests' one way to the BDSM Piano of the build); test:
//            test_plugin_pool.cpp's settings case, which writes one and finds it unchanged.
// SEE:       engine_processor.hpp (set_settings_file, settings_options); thread_settings.hpp (the entries).

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <memory>
#include <string>
#include <string_view>
#include <utility>

#include <catch2/catch_test_macros.hpp>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_data_structures/juce_data_structures.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include "engine_processor.hpp"
#include "piano_plugin.hpp"

namespace bdsm::plugin::test {

/// A BDSM Piano processor from createPluginFilter(), as a host gets it, but without the user's own thread
/// settings: with none it takes the automatic number of threads.
inline std::unique_ptr<EngineProcessor> make_piano() {
  std::unique_ptr<juce::AudioProcessor> p(createPluginFilter());
  auto* engine_processor = dynamic_cast<EngineProcessor*>(p.get());
  REQUIRE(engine_processor != nullptr);
  static_cast<void>(p.release());
  engine_processor->set_settings_file(juce::File::getSpecialLocation(juce::File::tempDirectory)
                                          .getChildFile("bdsm-tests-without-settings.settings"));
  return std::unique_ptr<EngineProcessor>(engine_processor);
}

/// A thread settings file of the test's own, removed at the end.
class SettingsFile {
 public:
  /// Not there yet: write() makes it.
  SettingsFile() = default;
  ~SettingsFile() { file_.deleteFile(); }
  SettingsFile(const SettingsFile&) = delete;
  SettingsFile& operator=(const SettingsFile&) = delete;

  /// Its entries, in place of those before; an empty text leaves the entry out.
  void write(const juce::String& threads, const juce::String& test_pool = {},
             const juce::String& pool_report = {}, const juce::String& threads_read = {}) {
    file_.deleteFile();
    juce::PropertiesFile properties(file_, EngineProcessor::settings_options());
    for (const auto& [name, text] :
         {std::pair{"threads", &threads}, std::pair{"threads_read", &threads_read},
          std::pair{"test_pool", &test_pool}, std::pair{"pool_report", &pool_report}}) {
      if (text->isNotEmpty()) properties.setValue(name, *text);
    }
    REQUIRE(properties.save());
  }
  /// Where it is.
  [[nodiscard]] const juce::File& file() const noexcept { return file_; }

 private:
  /// A name no other file has.
  const juce::File file_ = juce::File::createTempFile("settings");
};

/// Takes the place of JUCE's logger while it lives, and keeps what it is told.
class Log final : public juce::Logger {
 public:
  Log() : before_(juce::Logger::getCurrentLogger()) { juce::Logger::setCurrentLogger(this); }
  ~Log() override { juce::Logger::setCurrentLogger(before_); }
  /// What it was told since the last call.
  [[nodiscard]] std::string take() {
    std::string t;
    std::swap(t, text_);
    return t;
  }

 protected:
  void logMessage(const juce::String& message) override { text_ += message.toStdString() + "\n"; }

 private:
  juce::Logger* before_;  ///< the logger it stands in for
  std::string text_;      ///< what it was told
};

/// An environment variable set while this lives, then as it was.
class Environment {
 public:
  Environment(const char* name, const char* value) : name_(name) {
    if (const char* const before = std::getenv(name)) {
      had_ = true;
      before_ = before;
    }
    setenv(name, value, 1);
  }
  ~Environment() {
    if (had_) {
      setenv(name_, before_.c_str(), 1);
    } else {
      unsetenv(name_);
    }
  }
  Environment(const Environment&) = delete;
  Environment& operator=(const Environment&) = delete;

 private:
  const char* name_;    ///< the variable
  bool had_ = false;    ///< it was set
  std::string before_;  ///< to this
};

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

/// The one child of `parent` of type T whose tooltip begins like this, or whose text is this.
template <class T>
inline T& child(juce::Component& parent, const juce::String& begins) {
  T* found = nullptr;
  for (juce::Component* const c : parent.getChildren()) {
    auto* const it = dynamic_cast<T*>(c);
    if (it == nullptr) continue;
    juce::String text = it->getTooltip();
    if (auto* const button = dynamic_cast<juce::Button*>(c)) text << "|" << button->getButtonText();
    if (!text.startsWith(begins) && !text.endsWith("|" + begins)) continue;
    REQUIRE(found == nullptr);
    found = it;
  }
  REQUIRE(found != nullptr);
  return *found;
}

/// Largest |sample| of channel `ch` in [from, to).
inline float peak(const juce::AudioBuffer<float>& b, int ch, int from, int to) {
  float m = 0.0F;
  const float* x = b.getReadPointer(ch);
  for (int i = from; i < to; ++i) m = std::max(m, std::fabs(x[i]));
  return m;
}

/// Largest |sample| of the whole buffer.
inline float peak(const juce::AudioBuffer<float>& b) {
  float m = 0.0F;
  for (int ch = 0; ch < b.getNumChannels(); ++ch) m = std::max(m, peak(b, ch, 0, b.getNumSamples()));
  return m;
}

}  // namespace bdsm::plugin::test
