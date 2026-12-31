// -- Tests / The plug-in's processor: BDSM Piano through JUCE's API, with no host ---------------------------
// OBJECT:    BDSM Piano's processor (plugin/common, plugin/piano) as a host meets it: the host parameters
//            against the engine's table (spec map B26), the identity placeholders (B30), the buses (B28),
//            MIDI and parameters reaching the engine facade at their samples (B24), sample rates (B31) and
//            the JSON state with its migrations (B27).
// INVARIANT: what a host or a saved project holds on to (the parameters' IDs and their order, the names and
//            codes, the state's form) is written out here by hand, so that a change of any of it fails a
//            case; no test reads the settings of whoever runs it (plugin_test_util.hpp).
// ENFORCED:  test (these cases), on macOS, on Linux and under RealtimeSanitizer, over whichever engine the
//            build put into the plug-in.
// SEE:       engine_processor.hpp, piano_plugin.hpp and state.hpp (what is tested here); test_plugin_pool.cpp
//            (its threads); test_plugin_grand.cpp (the whole piano and its soundboards, in every build).

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <string_view>
#include <thread>
#include <type_traits>
#include <vector>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <juce_audio_processors/juce_audio_processors.h>

#include "bdsm/engine/piano_params.hpp"

#include "piano_plugin.hpp"
#include "plugin_test_util.hpp"

namespace {

namespace pp = bdsm::engine::piano::param;
using bdsm::engine::ParamKind;
using bdsm::plugin::EngineProcessor;
using bdsm::plugin::to_juce;
using bdsm::plugin::test::make_piano;
using bdsm::plugin::test::param;
using bdsm::plugin::test::peak;
using bdsm::plugin::test::plain;
using bdsm::plugin::test::set_plain;
using Catch::Approx;

constexpr double kRate = 48000.0;
constexpr int kBlock = 256;
/// This build's plug-in plays the stub (BDSM_PIANO_ENGINE), not the whole piano.
constexpr bool kStub = std::is_same_v<bdsm::plugin::piano::PianoEngine, bdsm::engine::StubPiano>;

// Never rename, reorder or remove one (params.hpp): hosts store these with every project.
constexpr std::array<std::string_view, 33> kHostIds{"output_gain_db",
                                                    "touch_gamma",
                                                    "hammer_speed_min_mps",
                                                    "hammer_speed_max_mps",
                                                    "damper_strength_scale",
                                                    "damper_ramp_min_s",
                                                    "damper_ramp_max_s",
                                                    "half_pedal_bite",
                                                    "half_pedal_width",
                                                    "una_corda_felt_scale",
                                                    "sostenuto_mode",
                                                    "case_noise_level_db",
                                                    "high_band_level_db",
                                                    "sidechain_monitor",
                                                    "soundboard",
                                                    "mic_a1_level_db",
                                                    "mic_a1_pan",
                                                    "mic_a1_trim_ms",
                                                    "mic_a1_mute",
                                                    "mic_a2_level_db",
                                                    "mic_a2_pan",
                                                    "mic_a2_trim_ms",
                                                    "mic_a2_mute",
                                                    "mic_b1_level_db",
                                                    "mic_b1_pan",
                                                    "mic_b1_trim_ms",
                                                    "mic_b1_mute",
                                                    "mic_b2_level_db",
                                                    "mic_b2_pan",
                                                    "mic_b2_trim_ms",
                                                    "mic_b2_mute",
                                                    "piano",
                                                    "metal"};

constexpr std::uint32_t fourcc(const char (&c)[5]) {
  return (static_cast<std::uint32_t>(static_cast<unsigned char>(c[0])) << 24U) |
         (static_cast<std::uint32_t>(static_cast<unsigned char>(c[1])) << 16U) |
         (static_cast<std::uint32_t>(static_cast<unsigned char>(c[2])) << 8U) |
         static_cast<std::uint32_t>(static_cast<unsigned char>(c[3]));
}

#define BDSM_TEST_STRINGIFY_IMPL(x) #x
#define BDSM_TEST_STRINGIFY(x) BDSM_TEST_STRINGIFY_IMPL(x)

void fill(juce::AudioBuffer<float>& b, float v) {
  for (int ch = 0; ch < b.getNumChannels(); ++ch) {
    juce::FloatVectorOperations::fill(b.getWritePointer(ch), v, b.getNumSamples());
  }
}

}  // namespace

TEST_CASE("BDSM Piano: the host parameters are the table's exposed entries, by stable ID", "[plugin][B26]") {
  const auto proc = make_piano();
  const juce::Array<juce::AudioProcessorParameter*>& host = proc->getParameters();
  REQUIRE(host.size() == static_cast<int>(kHostIds.size()));

  const auto table = proc->engine().params();
  std::size_t next = 0;
  for (const bdsm::engine::ParamSpec& spec : table) {
    INFO(std::string(spec.id));
    if (!bdsm::engine::exposed(spec)) {
      CHECK(proc->host_param(spec.id) == nullptr);  // reserved for M4: no host parameter
      continue;
    }
    REQUIRE(next < kHostIds.size());
    auto* p = dynamic_cast<juce::RangedAudioParameter*>(host[static_cast<int>(next)]);
    REQUIRE(p != nullptr);
    CHECK(spec.id == kHostIds[next]);
    CHECK(p->getParameterID() == to_juce(kHostIds[next]));
    CHECK(p == proc->host_param(spec.id));
    CHECK(p->getVersionHint() == (spec.id == "soundboard"       ? 2
                                  : spec.id.starts_with("mic_") ? 3
                                  : spec.id == "piano"          ? 4
                                  : spec.id == "metal"          ? 5
                                                                : bdsm::engine::piano::kTableVersion));
    // The instrument is built from these three.
    CHECK(p->isAutomatable() == (spec.id != "soundboard" && spec.id != "piano" && spec.id != "metal"));
    CHECK(p->getName(64) == to_juce(spec.name));
    CHECK(p->getLabel() == to_juce(spec.unit));
    const juce::NormalisableRange<float>& range = p->getNormalisableRange();
    CHECK(range.start == spec.min);
    CHECK(range.end == spec.max);
    CHECK(p->convertFrom0to1(p->getDefaultValue()) == Approx(spec.def).margin(1e-5));
    switch (spec.kind) {
      case ParamKind::continuous:
        CHECK(dynamic_cast<juce::AudioParameterFloat*>(p) != nullptr);
        CHECK(range.interval == spec.step);
        if (spec.skew_centre != 0.0F)
          CHECK(range.convertFrom0to1(0.5F) == Approx(spec.skew_centre).epsilon(1e-4));
        break;
      case ParamKind::toggle:
        CHECK(dynamic_cast<juce::AudioParameterBool*>(p) != nullptr);
        break;
      case ParamKind::choice: {
        auto* c = dynamic_cast<juce::AudioParameterChoice*>(p);
        REQUIRE(c != nullptr);
        REQUIRE(c->choices.size() == static_cast<int>(spec.choices.size()));
        for (std::size_t i = 0; i < spec.choices.size(); ++i) {
          CHECK(c->choices[static_cast<int>(i)] == to_juce(spec.choices[i]));
        }
        break;
      }
    }
    ++next;
  }
  CHECK(next == kHostIds.size());
}

TEST_CASE("BDSM Piano: a host writes a value with the digits it needs", "[plugin][B26]") {
  // JUCE's own text of a value without a step has seven decimal places.
  const auto p = make_piano();
  for (juce::AudioProcessorParameter* const each : p->getParameters()) {
    const auto* const f = dynamic_cast<juce::AudioParameterFloat*>(each);
    if (f == nullptr) continue;
    const juce::String text = each->getText(each->getValue(), 0);
    INFO(f->paramID.toStdString() << ": " << text.toStdString());
    const int places = text.fromFirstOccurrenceOf(".", false, false).length();
    CHECK(places >= 1);
    CHECK(places <= 3);
    // Read back it is the default itself, which has no more places.
    CHECK(std::abs(text.getFloatValue() - f->get()) < 1e-6F);
    CHECK(each->getText(each->getValue(), 2).length() <= 2);
  }
}

TEST_CASE("BDSM Piano: the identity placeholders are pinned", "[plugin][B30]") {
  // PLACEHOLDERS from plugin/identity.cmake. Change them there and here together, and only
  // before the first release: hosts find the plugin and its saved projects by them.
  CHECK(std::string_view(JucePlugin_Name) == "BDSM Piano");
  CHECK(std::string_view(JucePlugin_Manufacturer) == "Bounded Dissipative Solver and Modeler");
  CHECK(static_cast<std::uint32_t>(JucePlugin_ManufacturerCode) == fourcc("Bdsm"));
  CHECK(static_cast<std::uint32_t>(JucePlugin_PluginCode) == fourcc("Bdpn"));
  CHECK(std::string_view(BDSM_TEST_STRINGIFY(JucePlugin_CFBundleIdentifier)) == "org.example.bdsm.piano");
  CHECK(JucePlugin_IsSynth == 1);
  CHECK(JucePlugin_WantsMidiInput == 1);
  CHECK(JucePlugin_ProducesMidiOutput == 0);
  CHECK(JucePlugin_IsMidiEffect == 0);
  CHECK(make_piano()->getName() == "BDSM Piano");
}

// Claim: the main stereo output is on; the four that have the microphones by themselves, named by the
// channels that a host counts them as, and the sidechain are declared and off, until a host switches them on.
// Each is stereo or off, whatever the others are, and the main output can't be switched off.
TEST_CASE("BDSM Piano: five stereo outputs and a stereo sidechain, all but the first off by default",
          "[plugin][B28]") {
  const auto proc = make_piano();
  constexpr std::array<const char*, 5> kOutputs{"Output", "Output 3-4", "Output 5-6", "Output 7-8",
                                                "Output 9-10"};
  REQUIRE(proc->getBusCount(false) == static_cast<int>(kOutputs.size()));
  REQUIRE(proc->getBusCount(true) == 1);
  for (std::size_t o = 0; o < kOutputs.size(); ++o) {
    const juce::AudioProcessor::Bus& bus = *proc->getBus(false, static_cast<int>(o));
    CHECK(bus.getName() == kOutputs[o]);
    CHECK(bus.isEnabled() == (o == 0));
    CHECK(bus.getDefaultLayout() == juce::AudioChannelSet::stereo());
  }
  CHECK(proc->getChannelLayoutOfBus(false, 0) == juce::AudioChannelSet::stereo());
  CHECK(proc->getBus(true, 0)->getName() == "Sidechain");
  CHECK_FALSE(proc->getBus(true, 0)->isEnabled());
  CHECK(proc->getTotalNumInputChannels() == 0);
  CHECK(proc->acceptsMidi());
  CHECK_FALSE(proc->producesMidi());

  juce::AudioProcessor::BusesLayout layout;
  layout.outputBuses.add(juce::AudioChannelSet::stereo());
  layout.outputBuses.insertMultiple(1, juce::AudioChannelSet::disabled(), 4);
  layout.inputBuses.add(juce::AudioChannelSet::disabled());
  CHECK(proc->checkBusesLayoutSupported(layout));
  for (int some = 0; some < 16; ++some) {  // any of the further four on
    for (int o = 0; o < 4; ++o)
      layout.outputBuses.getReference(1 + o) =
          (some >> o) % 2 == 1 ? juce::AudioChannelSet::stereo() : juce::AudioChannelSet::disabled();
    CHECK(proc->checkBusesLayoutSupported(layout));
  }
  layout.outputBuses.getReference(3) = juce::AudioChannelSet::mono();
  CHECK_FALSE(proc->checkBusesLayoutSupported(layout));
  layout.outputBuses.getReference(3) = juce::AudioChannelSet::stereo();
  layout.inputBuses.getReference(0) = juce::AudioChannelSet::stereo();
  CHECK(proc->checkBusesLayoutSupported(layout));
  layout.inputBuses.getReference(0) = juce::AudioChannelSet::mono();
  CHECK_FALSE(proc->checkBusesLayoutSupported(layout));
  layout.inputBuses.getReference(0) = juce::AudioChannelSet::stereo();
  layout.outputBuses.getReference(0) = juce::AudioChannelSet::mono();
  CHECK_FALSE(proc->checkBusesLayoutSupported(layout));
  layout.outputBuses.getReference(0) = juce::AudioChannelSet::disabled();
  CHECK_FALSE(proc->checkBusesLayoutSupported(layout));

  CHECK(proc->getBus(true, 0)->enable(true));
  CHECK(proc->getTotalNumInputChannels() == 2);
  CHECK(proc->getBus(false, 3)->enable(true));
  CHECK(proc->getTotalNumOutputChannels() == 4);
  CHECK(proc->getChannelIndexInProcessBlockBuffer(false, 3, 0) == 2);  // behind the main one's two

  // JUCE's VST3 wrapper declares input bus 0 kMain unless these extensions say the plugin
  // has no main input: the sidechain must reach VST3 hosts as kAux.
  juce::VST3ClientExtensions* const vst3 = proc->getVST3ClientExtensions();
  REQUIRE(vst3 != nullptr);
  CHECK_FALSE(vst3->getPluginHasMainInput());
}

TEST_CASE("BDSM Piano: MIDI and host parameters reach the engine", "[plugin][B24]") {
  const auto proc = make_piano();
  proc->prepareToPlay(kRate, kBlock);
  juce::AudioBuffer<float> buffer(2, kBlock);
  juce::MidiBuffer midi;

  fill(buffer, 0.5F);  // whatever the host left there is overwritten
  proc->processBlock(buffer, midi);
  CHECK(peak(buffer) == 0.0F);

  // A note-on at sample 100 sounds from sample 100, on any channel, not before.
  midi.addEvent(juce::MidiMessage::noteOn(3, 60, static_cast<juce::uint8>(127)), 100);
  proc->processBlock(buffer, midi);
  CHECK(peak(buffer, 0, 0, 100) == 0.0F);
  CHECK(peak(buffer, 0, 100, kBlock) > 0.0F);
  CHECK(peak(buffer, 1, 100, kBlock) > 0.0F);
  CHECK(proc->engine().queued_events() == 0);
  CHECK(proc->engine().sample_time() == 2U * kBlock);

  // Host parameters are pushed with the next block, by index; stored-only ones too.
  midi.clear();
  set_plain(param(*proc, "output_gain_db"), -6.0F);
  set_plain(param(*proc, "sostenuto_mode"), 1.0F);
  set_plain(param(*proc, "touch_gamma"), 2.0F);
  CHECK(proc->engine().param(pp::output_gain_db) == 0.0F);
  proc->processBlock(buffer, midi);
  CHECK(proc->engine().param(pp::output_gain_db) == Approx(-6.0).margin(1e-4));
  CHECK(proc->engine().param(pp::sostenuto_mode) == 1.0F);
  CHECK(proc->engine().param(pp::touch_gamma) == Approx(2.0).epsilon(1e-5));

  // The note ends: a sine of the stub's is silent 50 ms after its release; a string of the piano's falls
  // under its damper and is far below what it was after a second.
  const float before = peak(buffer);
  midi.addEvent(juce::MidiMessage::noteOff(3, 60), 0);
  proc->processBlock(buffer, midi);
  midi.clear();
  const int blocks = kStub ? 20 : static_cast<int>(kRate) / kBlock;
  for (int b = 0; b < blocks; ++b) proc->processBlock(buffer, midi);
  CHECK(peak(buffer) <= (kStub ? 0.0F : 0.1F * before));
}

TEST_CASE("BDSM Piano: host values set before prepareToPlay apply from the first sample", "[plugin][B27]") {
  const auto proc = make_piano();
  set_plain(param(*proc, "output_gain_db"), -60.0F);
  set_plain(param(*proc, "sidechain_monitor"), 1.0F);
  proc->prepareToPlay(kRate, kBlock);
  CHECK(proc->engine().param(pp::output_gain_db) == -60.0F);
  CHECK(proc->engine().param(pp::sidechain_monitor) == 1.0F);
}

TEST_CASE("BDSM Piano: sidechain_monitor routes the sidechain to the output, through the engine",
          "[plugin][B28]") {
  const auto proc = make_piano();
  REQUIRE(proc->getBus(true, 0)->enable(true));
  juce::RangedAudioParameter& monitor = param(*proc, "sidechain_monitor");
  set_plain(monitor, 1.0F);
  proc->prepareToPlay(kRate, kBlock);
  juce::AudioBuffer<float> buffer(2, kBlock);
  juce::MidiBuffer midi;
  std::array<float, kBlock> in_l{};
  std::array<float, kBlock> in_r{};
  for (int i = 0; i < kBlock; ++i) {
    in_l[static_cast<std::size_t>(i)] = 0.25F * std::sin(0.05F * static_cast<float>(i));
    in_r[static_cast<std::size_t>(i)] = -0.125F * std::cos(0.03F * static_cast<float>(i));
  }
  const auto load_input = [&] {
    juce::FloatVectorOperations::copy(buffer.getWritePointer(0), in_l.data(), kBlock);
    juce::FloatVectorOperations::copy(buffer.getWritePointer(1), in_r.data(), kBlock);
  };

  for (int b = 0; b < 4; ++b) {
    load_input();
    proc->processBlock(buffer, midi);
  }
  float err = 0.0F;
  for (int i = 0; i < kBlock; ++i) {
    err = std::max(err, std::fabs(buffer.getSample(0, i) - in_l[static_cast<std::size_t>(i)]));
    err = std::max(err, std::fabs(buffer.getSample(1, i) - in_r[static_cast<std::size_t>(i)]));
  }
  CHECK(err < 1e-6F);

  // Monitor off: the sidechain no longer reaches the output, once the engine's 10 ms
  // smoother has settled (it snaps to its target within 1e-12, about 28 time constants).
  set_plain(monitor, 0.0F);
  for (int b = 0; b < 80; ++b) {
    load_input();
    proc->processBlock(buffer, midi);
  }
  CHECK(peak(buffer) == 0.0F);

  // Sidechain bus disabled again: the engine gets no input, whatever the buffer holds.
  set_plain(monitor, 1.0F);
  proc->releaseResources();
  REQUIRE(proc->getBus(true, 0)->enable(false));
  proc->prepareToPlay(kRate, kBlock);
  for (int b = 0; b < 4; ++b) {
    load_input();
    proc->processBlock(buffer, midi);
  }
  CHECK(peak(buffer) == 0.0F);
}

TEST_CASE("BDSM Piano: bypassed, it is silent but still follows MIDI", "[plugin]") {
  const auto proc = make_piano();
  proc->prepareToPlay(kRate, kBlock);
  juce::AudioBuffer<float> buffer(2, kBlock);
  juce::MidiBuffer midi;
  midi.addEvent(juce::MidiMessage::noteOn(1, 69, static_cast<juce::uint8>(100)), 0);
  proc->processBlockBypassed(buffer, midi);
  CHECK(peak(buffer) == 0.0F);
  midi.clear();
  proc->processBlock(buffer, midi);
  CHECK(peak(buffer) > 0.0F);  // the note-on of the bypassed block is sounding
}

TEST_CASE("BDSM Piano: a block with more MIDI than the engine's queue holds loses nothing", "[plugin][B24]") {
  const auto proc = make_piano();
  constexpr int kN = 512;
  proc->prepareToPlay(kRate, kN);
  juce::AudioBuffer<float> buffer(2, kN);
  juce::MidiBuffer midi;
  constexpr int kEvents = 3 * bdsm::engine::Engine::kMaxEventsPerBlock;
  for (int i = 0; i < kEvents; ++i) {
    const int pos = (i * kN) / kEvents;
    if (i % 3 == 0) {
      midi.addEvent(juce::MidiMessage::noteOn(1, 21 + (i % 88), static_cast<juce::uint8>(90)), pos);
    } else if (i % 3 == 1) {
      midi.addEvent(juce::MidiMessage::noteOff(1, 21 + ((i - 1) % 88)), pos);
    } else {
      midi.addEvent(juce::MidiMessage::controllerEvent(1, 64, i % 128), pos);
    }
  }
  const std::array<juce::uint8, 4> sysex{0xF0, 0x7E, 0x01, 0xF7};  // refused by the engine
  midi.addEvent(sysex.data(), static_cast<int>(sysex.size()), 7);
  proc->processBlock(buffer, midi);
  CHECK(proc->engine().dropped_events() == 0);
  CHECK(proc->engine().queued_events() == 0);
  CHECK(proc->engine().sample_time() == static_cast<std::uint64_t>(kN));
  CHECK(std::isfinite(peak(buffer)));
}

// Claim: a block with more events than the queue holds is rendered in parts, and each event still acts at its
// own sample. Method: 3,000 notes in one block of 512 samples, against the same notes at the same samples in
// eight blocks of 64.
TEST_CASE("BDSM Piano: a flooded block's events act at their samples", "[plugin][B24]") {
  constexpr int kN = 512;
  constexpr int kPart = 64;
  constexpr int kEvents = 3000;
  const auto whole = make_piano();
  const auto parts = make_piano();
  whole->prepareToPlay(kRate, kN);
  parts->prepareToPlay(kRate, kN);
  juce::MidiBuffer all;
  std::array<juce::MidiBuffer, kN / kPart> part;
  for (int i = 0; i < kEvents; ++i) {
    const int at = i * kN / kEvents;
    const int note = 21 + (i * 37) % 88;
    const auto m = i % 2 == 0 ? juce::MidiMessage::noteOn(1, note, static_cast<juce::uint8>(40))
                              : juce::MidiMessage::noteOff(1, note);
    all.addEvent(m, at);
    part[static_cast<std::size_t>(at / kPart)].addEvent(m, at % kPart);
  }
  juce::AudioBuffer<float> want(2, kN);
  whole->processBlock(want, all);
  CHECK(peak(want) > 0.0F);
  for (int p = 0; p < kN / kPart; ++p) {
    juce::AudioBuffer<float> buffer(2, kPart);
    parts->processBlock(buffer, part[static_cast<std::size_t>(p)]);
    INFO("part " << p);
    CHECK(std::memcmp(buffer.getReadPointer(0), want.getReadPointer(0) + p * kPart, kPart * sizeof(float)) ==
          0);
  }
}

// Claim: a reset silences what sounds. Method: a note, a reset, a block.
TEST_CASE("BDSM Piano: a reset silences what sounds", "[plugin][B24]") {
  const auto proc = make_piano();
  proc->prepareToPlay(kRate, kBlock);
  juce::AudioBuffer<float> buffer(2, kBlock);
  juce::MidiBuffer midi;
  midi.addEvent(juce::MidiMessage::noteOn(1, 69, static_cast<juce::uint8>(100)), 0);
  proc->processBlock(buffer, midi);
  CHECK(peak(buffer) > 0.0F);
  proc->reset();
  midi.clear();
  proc->processBlock(buffer, midi);
  CHECK(peak(buffer) == 0.0F);
}

// Claim: a host that prepares with a block length below zero gets an instance that plays. Method: -1.
/// A processor that takes its time to choose its plan, and that knows whether it is still there.
class SlowPlan final : public bdsm::plugin::Processor<bdsm::engine::StubPiano> {
 public:
  /// What the test and the plan know of each other. It outlives the processor.
  struct Shared {
    std::atomic<bool> slow{false};      ///< the next plan takes its time
    std::atomic<bool> choosing{false};  ///< it has begun
    std::atomic<bool> let_go{false};    ///< it may end
    std::atomic<bool> gone{false};      ///< the processor's own part has been destroyed
    std::atomic<bool> outlived{
        false};  ///< which the plan has seen: it was chosen in something that was no more
  };
  explicit SlowPlan(Shared& shared) : Processor(bdsm::plugin::piano::info()), shared_(shared) {}
  ~SlowPlan() override {
    end_watch();
    shared_.gone = true;
  }

 private:
  std::string choose_plan() override {
    if (!shared_.slow) return {};
    shared_.choosing = true;
    while (!shared_.let_go) std::this_thread::yield();
    if (shared_.gone) shared_.outlived = true;
    return {};
  }
  Shared& shared_;
};

// Claim: an instance that goes while the timer's callback prepares it anew, which for a VST3 on Linux is
// another thread's, waits for that callback to end before anything of it goes.
TEST_CASE("BDSM Piano: an instance that goes waits for the timer", "[plugin][pool]") {
  SlowPlan::Shared shared;
  auto p = std::make_unique<SlowPlan>(shared);
  p->set_settings_file(juce::File::getSpecialLocation(juce::File::tempDirectory)
                           .getChildFile("bdsm-tests-without-settings.settings"));
  p->prepareToPlay(kRate, kBlock);
  shared.slow = true;
  set_plain(param(*p, "soundboard"), 1.0F);  // the piano is built from it: the timer's look prepares again
  std::thread timer([at = p.get()] { (void)at->watch_threads(); });
  while (!shared.choosing) std::this_thread::yield();
  bool gone_early = true;
  std::thread later([&] {
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    gone_early = shared.gone;
    shared.let_go = true;
  });
  p.reset();
  timer.join(), later.join();
  CHECK_FALSE(gone_early);
  CHECK(shared.gone);
  CHECK_FALSE(shared.outlived);
}

TEST_CASE("BDSM Piano: a prepare with no block length", "[plugin][B31]") {
  const auto proc = make_piano();
  proc->prepareToPlay(kRate, -1);
  CHECK(proc->engine().prepared());
}

TEST_CASE("BDSM Piano: plays at 44.1 to 192 kHz; a failed prepare renders silence", "[plugin][B31]") {
  for (const double rate : {44100.0, 48000.0, 88200.0, 96000.0, 192000.0}) {
    INFO(rate);
    const auto proc = make_piano();
    proc->prepareToPlay(rate, kBlock);
    juce::AudioBuffer<float> buffer(2, kBlock);
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(1, 108, static_cast<juce::uint8>(127)), 0);
    proc->processBlock(buffer, midi);
    CHECK(peak(buffer) > 0.0F);
    CHECK(peak(buffer) < 1.0F);
  }
  const auto proc = make_piano();
  proc->prepareToPlay(0.0, kBlock);
  CHECK_FALSE(proc->engine().prepared());
  juce::AudioBuffer<float> buffer(2, kBlock);
  fill(buffer, 0.5F);
  juce::MidiBuffer midi;
  midi.addEvent(juce::MidiMessage::noteOn(1, 60, static_cast<juce::uint8>(127)), 0);
  proc->processBlock(buffer, midi);
  CHECK(peak(buffer) == 0.0F);
}

TEST_CASE("BDSM Piano: the state is JSON schema 1 and restores every host parameter", "[plugin][B27]") {
  const auto a = make_piano();
  set_plain(param(*a, "output_gain_db"), -12.5F);
  set_plain(param(*a, "touch_gamma"), 2.0F);
  set_plain(param(*a, "damper_ramp_min_s"), 0.0123F);
  set_plain(param(*a, "sostenuto_mode"), 1.0F);
  set_plain(param(*a, "sidechain_monitor"), 1.0F);
  juce::MemoryBlock block;
  a->getStateInformation(block);

  const juce::var json = juce::JSON::parse(block.toString());
  REQUIRE(json.isObject());
  CHECK(json["schema"].toString() == "bdsm-piano-state/1");
  CHECK(json["scene"].toString() == "builtin:grand-placeholder/1");
  CHECK(json["meta"].isObject());
  const juce::var params = json["params"];
  REQUIRE(params.isObject());
  CHECK(params.getDynamicObject()->getProperties().size() == static_cast<int>(kHostIds.size()));
  CHECK(static_cast<double>(params["output_gain_db"]) == Approx(-12.5));
  CHECK(static_cast<double>(params["sostenuto_mode"]) == 1.0);
  CHECK_FALSE(params.hasProperty("string_tension_scale"));  // reserved: no host parameter, not stored

  const auto b = make_piano();
  b->setStateInformation(block.getData(), static_cast<int>(block.getSize()));
  for (const std::string_view id : kHostIds) {
    INFO(std::string(id));
    CHECK(plain(param(*b, id)) == Approx(plain(param(*a, id))).epsilon(1e-6).margin(1e-7));
  }
}

TEST_CASE("BDSM Piano: a state without a parameter gives it its default; unknown IDs and meta",
          "[plugin][B27]") {
  const auto p = make_piano();
  set_plain(param(*p, "touch_gamma"), 3.0F);
  const juce::String older = R"({"schema": "bdsm-piano-state/1", "scene": "builtin:grand-placeholder/1",
      "params": {"output_gain_db": -3.0, "no_such_param": 5, "sidechain_monitor": true},
      "meta": {"name": "Soft", "tags": ["a", "b"]}})";
  REQUIRE(p->load_state_json(older));
  CHECK(plain(param(*p, "output_gain_db")) == Approx(-3.0));
  CHECK(plain(param(*p, "touch_gamma")) == Approx(1.0));  // missing: its default
  CHECK(plain(param(*p, "sidechain_monitor")) == 1.0F);
  const juce::var saved = juce::JSON::parse(p->state_json());
  CHECK(saved["meta"]["name"].toString() == "Soft");
  CHECK(saved["meta"]["tags"].size() == 2);
  CHECK_FALSE(saved["params"].hasProperty("no_such_param"));

  // Out-of-range and non-numeric values: sanitized like the engine does, or the default.
  REQUIRE(p->load_state_json(
      R"({"schema": "bdsm-piano-state/1", "params": {"output_gain_db": 1e9, "touch_gamma": "loud"}})"));
  CHECK(plain(param(*p, "output_gain_db")) == Approx(12.0));
  CHECK(plain(param(*p, "touch_gamma")) == Approx(1.0));
}

namespace {

using Values = std::array<float, kHostIds.size()>;

Values host_values(const EngineProcessor& p) {
  Values v{};
  for (std::size_t i = 0; i < kHostIds.size(); ++i) v[i] = plain(param(p, kHostIds[i]));
  return v;
}

/// How many floats differ bit for bit (B24's and B35's null tests compare samples so).
template <class Floats>
int differing(const Floats& a, const Floats& b) {
  REQUIRE(a.size() == b.size());
  int n = 0;
  for (std::size_t i = 0; i < a.size(); ++i) {
    if (std::bit_cast<std::uint32_t>(a[i]) != std::bit_cast<std::uint32_t>(b[i])) ++n;
  }
  return n;
}

/// Every host parameter at a random normalized value, as host automation leaves them.
void randomize(EngineProcessor& p, juce::Random& rng) {
  for (const std::string_view id : kHostIds) param(p, id).setValueNotifyingHost(rng.nextFloat());
}

/// Six notes, then their release: 20 blocks, both channels, every sample.
std::vector<float> render_notes(EngineProcessor& p) {
  p.prepareToPlay(kRate, kBlock);
  juce::AudioBuffer<float> buffer(2, kBlock);
  juce::MidiBuffer midi;
  std::vector<float> out;
  for (int b = 0; b < 20; ++b) {
    midi.clear();
    if (b == 0) {
      for (int k = 0; k < 6; ++k) {
        midi.addEvent(juce::MidiMessage::noteOn(1, 48 + 5 * k, static_cast<juce::uint8>(30 + 15 * k)),
                      17 * k);
      }
    }
    if (b == 10) {
      for (int k = 0; k < 6; ++k) midi.addEvent(juce::MidiMessage::noteOff(1, 48 + 5 * k), 3 * k);
    }
    p.processBlock(buffer, midi);
    for (int ch = 0; ch < 2; ++ch) {
      out.insert(out.end(), buffer.getReadPointer(ch), buffer.getReadPointer(ch) + kBlock);
    }
  }
  return out;
}

}  // namespace

TEST_CASE("BDSM Piano: a saved state loads back exactly, and loading it again changes nothing",
          "[plugin][B27]") {
  // Into a new instance and into one holding other values; each load twice. A state that
  // moved by a bit would break the null tests across a save and reopen (B24, B35).
  juce::Random rng(20261205);
  int changed = 0;
  int json_changed = 0;
  for (int trial = 0; trial < 200; ++trial) {
    const auto a = make_piano();
    randomize(*a, rng);
    const juce::String saved = a->state_json();
    const auto fresh = make_piano();
    const auto used = make_piano();
    randomize(*used, rng);
    for (EngineProcessor* b : {fresh.get(), used.get()}) {
      for (int load = 0; load < 2; ++load) {
        REQUIRE(b->load_state_json(saved));
        changed += differing(host_values(*b), host_values(*a));
        if (b->state_json() != saved) ++json_changed;
      }
    }
  }
  CHECK(changed == 0);
  CHECK(json_changed == 0);

  // A hundred saves and loads through one instance: no drift.
  const auto p = make_piano();
  randomize(*p, rng);
  const Values start = host_values(*p);
  for (int cycle = 0; cycle < 100; ++cycle) REQUIRE(p->load_state_json(p->state_json()));
  CHECK(differing(host_values(*p), start) == 0);
}

TEST_CASE("BDSM Piano: a value on a parameter's grid, a default and a missing value load exactly",
          "[plugin][B27]") {
  const auto fresh = make_piano();
  const Values defaults = host_values(*fresh);
  for (std::size_t i = 0; i < kHostIds.size(); ++i) {
    INFO(std::string(kHostIds[i]));
    const int index = bdsm::engine::find_param(bdsm::engine::piano::kParams, kHostIds[i]);
    REQUIRE(index >= 0);
    CHECK(defaults[i] == bdsm::engine::piano::kParams[static_cast<std::size_t>(index)].def);
  }

  juce::Random rng(88);
  const auto p = make_piano();
  randomize(*p, rng);  // away from the defaults
  REQUIRE(p->load_state_json(R"({"schema": "bdsm-piano-state/1", "params": {
      "output_gain_db": -9.0, "case_noise_level_db": -12.3, "half_pedal_width": 0.3,
      "hammer_speed_max_mps": 7.25}})"));
  CHECK(plain(param(*p, "output_gain_db")) == -9.0F);
  CHECK(plain(param(*p, "case_noise_level_db")) == -12.3F);
  CHECK(plain(param(*p, "half_pedal_width")) == 0.3F);
  CHECK(plain(param(*p, "hammer_speed_max_mps")) == 7.25F);
  const Values loaded = host_values(*p);
  for (std::size_t i = 0; i < kHostIds.size(); ++i) {
    const std::string_view id = kHostIds[i];
    if (id == "output_gain_db" || id == "case_noise_level_db" || id == "half_pedal_width" ||
        id == "hammer_speed_max_mps") {
      continue;
    }
    INFO(std::string(id));
    // Missing from the state: exactly its default. Only the metal in the bass is off then, as it was in every
    // project from before there was a switch for it: they are to sound as they did.
    const float want = id == "metal" ? 0.0F : defaults[i];
    CHECK(std::bit_cast<std::uint32_t>(loaded[i]) == std::bit_cast<std::uint32_t>(want));
  }

  // The defaults written out, as a new instance saves them.
  randomize(*p, rng);
  REQUIRE(p->load_state_json(fresh->state_json()));
  CHECK(differing(host_values(*p), defaults) == 0);

  // A host's reset to default: the default's normalized value, back to the default exactly.
  randomize(*p, rng);
  for (const std::string_view id : kHostIds)
    param(*p, id).setValueNotifyingHost(param(*p, id).getDefaultValue());
  CHECK(differing(host_values(*p), defaults) == 0);
}

TEST_CASE("BDSM Piano: an instance that loads another's state renders the same samples",
          "[plugin][B27][B24]") {
  // A new instance's own state, and a state with other values, into a new instance and into
  // one that held other values: every sample bit for bit.
  juce::Random rng(5);
  const auto other = make_piano();
  randomize(*other, rng);
  for (const bool defaults : {true, false}) {
    INFO((defaults ? "a new instance's state" : "a state with random values"));
    const auto a = make_piano();
    if (!defaults) REQUIRE(a->load_state_json(other->state_json()));
    const juce::String saved = a->state_json();
    const std::vector<float> expected = render_notes(*a);
    REQUIRE(std::ranges::any_of(expected, [](float x) { return x != 0.0F; }));
    const auto fresh = make_piano();
    const auto used = make_piano();
    randomize(*used, rng);
    for (EngineProcessor* b : {fresh.get(), used.get()}) {
      REQUIRE(b->load_state_json(saved));
      CHECK(differing(render_notes(*b), expected) == 0);
    }
  }
}

TEST_CASE("BDSM Piano: a state it cannot read changes nothing", "[plugin][B27]") {
  const auto p = make_piano();
  juce::RangedAudioParameter& gain = param(*p, "output_gain_db");
  set_plain(gain, -7.0F);
  const char* const bad[] = {
      "",
      "not json",
      "[1, 2]",
      R"({"params": {"output_gain_db": 0}})",
      R"({"schema": 1, "params": {"output_gain_db": 0}})",
      R"({"schema": "bdsm-piano-state/2", "params": {"output_gain_db": 0}})",
      R"({"schema": "bdsm-piano-state/1", "params": [0]})",
  };
  for (const char* text : bad) {
    INFO(text);
    CHECK_FALSE(p->load_state_json(text));
    CHECK(plain(gain) == Approx(-7.0));
  }
  const std::array<unsigned char, 6> bytes{0xFF, 0x00, 0x7B, 0x22, 0xC3, 0x28};
  p->setStateInformation(bytes.data(), static_cast<int>(bytes.size()));
  p->setStateInformation(nullptr, 0);
  CHECK(plain(gain) == Approx(-7.0));
}

namespace {

bool rename_gain(juce::DynamicObject& state) {
  juce::DynamicObject* params = state.getProperty("params").getDynamicObject();
  if (params == nullptr) return false;
  if (params->hasProperty("gain")) {
    params->setProperty("output_gain_db", params->getProperty("gain"));
    params->removeProperty("gain");
  }
  return true;
}
bool reject(juce::DynamicObject& /*state*/) { return false; }
bool accept(juce::DynamicObject& /*state*/) { return true; }

constexpr std::array<bdsm::plugin::StateMigration, 2> kTestMigrations{{
    {.from = "bdsm-test-state/1", .to = "bdsm-test-state/2", .apply = rename_gain},
    {.from = "bdsm-test-state/0", .to = "bdsm-test-state/1", .apply = reject},
}};
constexpr bdsm::plugin::PluginInfo kTestInfo{.state_schema = "bdsm-test-state/2",
                                             .scene = "builtin:test/1",
                                             .sidechain = false,
                                             .migrations = kTestMigrations};

}  // namespace

TEST_CASE("Plugin state: migrations bring an older schema to the current one", "[plugin][B27]") {
  bdsm::plugin::piano::PianoProcessor p(kTestInfo);
  CHECK(p.getBusCount(true) == 0);  // no sidechain declared
  REQUIRE(p.load_state_json(R"({"schema": "bdsm-test-state/1", "params": {"gain": -9.0}})"));
  CHECK(plain(param(p, "output_gain_db")) == Approx(-9.0));
  CHECK(juce::JSON::parse(p.state_json())["schema"].toString() == "bdsm-test-state/2");
  CHECK(juce::JSON::parse(p.state_json())["scene"].toString() == "builtin:test/1");

  CHECK_FALSE(p.load_state_json(R"({"schema": "bdsm-test-state/0", "params": {"gain": 0}})"));
  CHECK_FALSE(p.load_state_json(R"({"schema": "bdsm-test-state/7", "params": {}})"));
  CHECK(plain(param(p, "output_gain_db")) == Approx(-9.0));

  constexpr std::array<bdsm::plugin::StateMigration, 2> kLoop{{
      {.from = "a", .to = "b", .apply = accept},
      {.from = "b", .to = "a", .apply = accept},
  }};
  juce::DynamicObject state;
  state.setProperty("schema", "a");
  CHECK_FALSE(bdsm::plugin::migrate_state(state, "c", kLoop));
  state.setProperty("schema", "a");
  CHECK(bdsm::plugin::migrate_state(state, "b", kLoop));
  CHECK(state.getProperty("schema").toString() == "b");
}
