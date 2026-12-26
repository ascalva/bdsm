// -- Tests / The whole piano in the plug-in: BDSM Piano's processor over GrandPiano -------------------------
// OBJECT:    what BDSM Piano is once it plays the whole piano (BDSM_PIANO_ENGINE at grand): the processor
//            over GrandPiano, played, prepared, saved and loaded as a host does it, with threads and
//            without.
// INVARIANT: these cases name the engine themselves, so they run in every build, whichever engine the
//            plug-in was built with; what they compare with is the engine alone, without JUCE and without
//            threads.
// ENFORCED:  test (these cases), each with a TIMEOUT, those with threads RUN_SERIAL
//            (tests/plugin/CMakeLists.txt), on macOS, on Linux and under RealtimeSanitizer.
// SEE:       test_grand_piano.cpp (the engine against the piano alone); test_plugin*.cpp (everything else a
//            processor does, over the engine the build chose: all of it runs over the whole piano in a build
//            with BDSM_PIANO_ENGINE=grand); piano_plugin.hpp (the switch).
//
// Why these few are enough here. The processor does not know what it plays: parameters, buses, state and
// threads go through Engine, and their tests run over whichever engine is built in. What can differ is what
// an engine does behind that: how long a prepare takes and whether it keeps anything, whether every message
// finds its way, whether its jobs run on the pools the plug-in makes, and how long it rings on.

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <memory>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <juce_audio_processors/juce_audio_processors.h>

#include "bdsm/engine/grand_piano.hpp"
#include "bdsm/engine/piano_params.hpp"

#include "engine_processor.hpp"
#include "piano_plugin.hpp"
#include "plugin_test_util.hpp"

namespace {

using bdsm::engine::GrandPiano;
using bdsm::plugin::PluginInfo;
using bdsm::plugin::PoolReport;
using bdsm::plugin::test::param;
using bdsm::plugin::test::set_plain;
using bdsm::plugin::test::SettingsFile;

namespace pp = bdsm::engine::piano::param;

/// The processor under test.
using Grand = bdsm::plugin::Processor<GrandPiano>;

constexpr double kRate = 48000.0;
constexpr int kBlock = 256;
constexpr int kBlocks = 24;  ///< the length of a performance

/// BDSM Piano's description of itself in a build that plays the whole piano.
const PluginInfo& grand_info() {
  static const PluginInfo kInfo = [] {
    PluginInfo i = bdsm::plugin::piano::info();
    i.tail_s = std::numeric_limits<double>::infinity();
    return i;
  }();
  return kInfo;
}

/// An instance under the settings in `file`: those of a file that is not there unless it has been written.
std::unique_ptr<Grand> make_grand(const SettingsFile& file) {
  auto p = std::make_unique<Grand>(grand_info());
  p->set_settings_file(file.file());
  return p;
}

/// Block b of a performance: a chord, the pedal, a key let go under it, single notes, the pedal up.
juce::MidiBuffer midi_of(int b) {
  juce::MidiBuffer m;
  const auto on = [&m](int note, int velocity, int at) {
    m.addEvent(juce::MidiMessage::noteOn(1, note, static_cast<juce::uint8>(velocity)), at);
  };
  if (b == 0) {
    on(36, 80, 0);
    on(55, 70, 17);
    on(64, 70, 17);
    on(96, 60, 255);
  }
  if (b == 3) m.addEvent(juce::MidiMessage::controllerEvent(1, 64, 127), 40);
  if (b == 5) m.addEvent(juce::MidiMessage::noteOff(1, 55), 100);
  if (b % 4 == 2) on(48 + 5 * (b % 7), 50 + b, (37 * b) % kBlock);
  if (b == 20) m.addEvent(juce::MidiMessage::controllerEvent(1, 64, 0), 9);
  return m;
}

/// The performance through a prepared instance, both channels, one after the other in each block.
std::vector<float> played(Grand& p) {
  std::vector<float> out;
  juce::AudioBuffer<float> buffer(2, kBlock);
  for (int b = 0; b < kBlocks; ++b) {
    juce::MidiBuffer midi = midi_of(b);
    buffer.clear();
    p.processBlock(buffer, midi);
    for (int c = 0; c < 2; ++c)
      out.insert(out.end(), buffer.getReadPointer(c), buffer.getReadPointer(c) + kBlock);
  }
  return out;
}

/// The same from the engine alone, at `rate`, with these values of its parameters from the start.
std::vector<float> alone(double rate, const std::vector<std::pair<int, float>>& values) {
  GrandPiano engine;
  for (const auto& [index, value] : values) REQUIRE(engine.set_param(index, value));
  REQUIRE(engine.prepare(rate, kBlock) == bdsm::Status::ok);
  std::vector<float> out;
  std::array<float, kBlock> l{};
  std::array<float, kBlock> r{};
  for (int b = 0; b < kBlocks; ++b) {
    for (const juce::MidiMessageMetadata m : midi_of(b))
      REQUIRE(engine.push_midi(m.data, m.numBytes, m.samplePosition));
    engine.process(l.data(), r.data(), kBlock);
    out.insert(out.end(), l.begin(), l.end());
    out.insert(out.end(), r.begin(), r.end());
  }
  return out;
}

/// The same samples, bit for bit, and not silence.
bool same_sound(const std::vector<float>& a, const std::vector<float>& b) {
  float loudest = 0.0F;
  for (const float x : a) loudest = std::max(loudest, std::fabs(x));
  return loudest > 0.01F && a.size() == b.size() &&
         std::memcmp(a.data(), b.data(), a.size() * sizeof(float)) == 0;
}

}  // namespace

// Claim: through the plug-in a host hears the piano, and is told that it rings on without end. Method: a
// performance through the processor without threads, against the engine alone, bit for bit.
TEST_CASE("BDSM Piano with the whole piano: a host hears it", "[plugin][grand][B24]") {
  SettingsFile file;
  file.write("off");
  const auto p = make_grand(file);
  p->prepareToPlay(kRate, kBlock);
  CHECK(same_sound(played(*p), alone(kRate, {})));
  CHECK(std::isinf(p->getTailLengthSeconds()));
}

// Claim: what a host sets reaches the piano, before a prepare and while it plays, and a saved state gives
// another instance the same sound. Method: three levels set before the prepare, against the engine alone with
// the same three; the state of that instance loaded into a new one that has been prepared already, which then
// is prepared again, as a host does that opens a project.
TEST_CASE("BDSM Piano with the whole piano: parameters and state", "[plugin][grand][B27]") {
  SettingsFile file;
  file.write("off");
  const auto a = make_grand(file);
  set_plain(param(*a, "output_gain_db"), -6.0F);
  set_plain(param(*a, "high_band_level_db"), -20.0F);
  set_plain(param(*a, "case_noise_level_db"), 6.0F);
  a->prepareToPlay(kRate, kBlock);
  const std::vector<float> want =
      alone(kRate,
            {{pp::output_gain_db, -6.0F}, {pp::high_band_level_db, -20.0F}, {pp::case_noise_level_db, 6.0F}});
  CHECK(same_sound(played(*a), want));
  CHECK_FALSE(same_sound(alone(kRate, {}), want));  // the levels are heard

  juce::MemoryBlock state;
  a->getStateInformation(state);
  const auto b = make_grand(file);
  b->prepareToPlay(kRate, kBlock);
  b->setStateInformation(state.getData(), static_cast<int>(state.getSize()));
  b->prepareToPlay(kRate, kBlock);
  CHECK(same_sound(played(*b), want));
}

// Claim: a host that prepares again at the same rate, as it does when its buffer changes, keeps the piano,
// and one that changes the rate gets a new one; both then play from rest. Method: the piano's address and its
// rate, and the samples against the engine alone at each rate.
TEST_CASE("BDSM Piano with the whole piano: prepared again", "[plugin][grand][B31]") {
  SettingsFile file;
  file.write("off");
  const auto p = make_grand(file);
  p->prepareToPlay(kRate, kBlock);
  const auto* const piano = p->concrete_engine().piano();
  REQUIRE(piano != nullptr);
  (void)played(*p);  // and in the middle of its sound:
  p->prepareToPlay(kRate, 2 * kBlock);
  CHECK(p->concrete_engine().piano() == piano);
  CHECK(same_sound(played(*p), alone(kRate, {})));
  p->prepareToPlay(44100.0, kBlock);
  REQUIRE(p->concrete_engine().piano() != nullptr);
  CHECK(p->concrete_engine().piano()->spec().fs == 44100.0);
  CHECK(same_sound(played(*p), alone(44100.0, {})));
}

// Claim: on the plug-in's own threads the piano gives the samples it gives alone, for a render to a file and
// in the test mode of the live pool, and its workers take part. Method: three participants on the offline
// pool, two on the real-time one with workers of the ordinary class, each block opened for all of them.
TEST_CASE("BDSM Piano with the whole piano: on the plug-in's threads", "[plugin][pool][grand]") {
  const std::vector<float> want = alone(kRate, {});
  for (const char* const mode : {"offline:3", "realtime-normal:2"}) {
    INFO(mode);
    SettingsFile file;
    file.write("", mode);
    const auto p = make_grand(file);
    p->setNonRealtime(juce::String(mode).startsWith("offline"));
    p->prepareToPlay(kRate, kBlock);
    CHECK(same_sound(played(*p), want));
    const PoolReport r = p->thread_report();
    CHECK(r.full == r.blocks);
    CHECK(r.blocks >= static_cast<std::uint64_t>(kBlocks));
    CHECK(p->engine().refused_blocks() == 0);
    CHECK(p->concrete_engine().piano()->last_job_status() == bdsm::Status::ok);
  }
}
