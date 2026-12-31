#pragma once
// -- Tests / The plug-in over the whole piano: what its test files share ------------------------------------
// OBJECT:    an instance of the processor over GrandPiano (make_grand), a performance as a host gives it
//            (midi_of, played), the same from the engine alone (alone, alone_heard), and for each piano a
//            computed board that is made up: the live one's table as bytes and in a file (made_board,
//            BoardFile), the full one's and the microphones' files (made_full_board, made_mics), and a
//            folder to put them in (Folder).
// INVARIANT: the engine alone knows nothing of JUCE, of threads or of files; the numbers are the same in
//            every run; no user's settings are read.
// ENFORCED:  by construction.
// SEE:       test_plugin_grand.cpp, test_plugin_boards.cpp, test_plugin_second.cpp, test_plugin_mics.cpp and
//            test_plugin_tuning.cpp (the users); made_live_board.hpp and grand_full_fixture.hpp (the boards);
//            mic_bytes_fixture.hpp (the microphones' files); plugin_test_util.hpp (what all of the plug-in's
//            tests share).

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <limits>
#include <memory>
#include <numeric>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <juce_audio_processors/juce_audio_processors.h>

#include "bdsm/assemblies/piano_model.hpp"
#include "bdsm/assemblies/piano_spec.hpp"
#include "bdsm/assemblies/piano_tuning.hpp"
#include "bdsm/config.hpp"
#include "bdsm/engine/engine.hpp"
#include "bdsm/engine/full_grand.hpp"
#include "bdsm/engine/grand_microphones.hpp"
#include "bdsm/engine/grand_piano.hpp"
#include "bdsm/engine/mic_rig.hpp"
#include "bdsm/engine/piano_params.hpp"

#include "engine_processor.hpp"
#include "grand_full_fixture.hpp"
#include "made_live_board.hpp"
#include "mic_bytes_fixture.hpp"
#include "piano_plugin.hpp"
#include "plugin_test_util.hpp"

namespace bdsm::plugin::test::grand {

using bdsm::engine::GrandPiano;

/// The processor under test.
using Grand = bdsm::plugin::piano::GrandProcessor;

inline constexpr double kRate = 48000.0;
inline constexpr int kBlock = 256;
inline constexpr int kBlocks = 24;  ///< the length of a performance
/// The output's level where movable microphones hear the piano [dB]: made-up filters are loud.
inline constexpr float kQuietDb = -24.0F;

/// BDSM Piano's description of itself in a build that plays the whole piano.
inline const PluginInfo& grand_info() {
  static const PluginInfo kInfo = [] {
    PluginInfo i = bdsm::plugin::piano::info();
    i.tail_s = std::numeric_limits<double>::infinity();
    return i;
  }();
  return kInfo;
}

/// An instance under the settings in `file`: those of a file that is not there unless it has been written.
inline std::unique_ptr<Grand> make_grand(const SettingsFile& file) {
  auto p = std::make_unique<Grand>(grand_info());
  p->set_settings_file(file.file());
  return p;
}

/// A host's transport, of which it says only whether it runs. It has to outlive the instance that asks it.
struct Transport final : juce::AudioPlayHead {
  bool runs = false;  ///< what the instance hears at the end of its next block

  /// JUCE's question.
  juce::Optional<PositionInfo> getPosition() const override {
    PositionInfo at;
    at.setIsPlaying(runs);
    return at;
  }
};

/// Block b of a performance: a chord, the pedal, a key let go under it, single notes, the pedal up.
inline juce::MidiBuffer midi_of(int b) {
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

/// The table of a made-up live board with a place for every string of this piano; each piano has another one,
/// made when it is first asked for. It is no soundboard that anybody would play, but every number of it is
/// heard.
inline const std::vector<std::byte>& made_board(PianoModel model = PianoModel::grand_211) {
  static std::array<std::vector<std::byte>, bdsm::kPianoModels> files;
  std::vector<std::byte>& file = files[static_cast<std::size_t>(model)];
  if (!file.empty()) return file;
  const PianoSpec spec = bdsm::default_piano_spec(kRate, model);
  bdsmtest::MadeLive::Size size;
  size.note.clear(), size.unison.clear();
  for (int k = 0; k < PianoSpec::kKeys; ++k)
    for (int i = 0; i < spec.keys[k].key.unison; ++i) {
      size.note.push_back(static_cast<std::uint8_t>(PianoSpec::kLowestNote + k));
      size.unison.push_back(static_cast<std::uint8_t>(i));
    }
  if (model != PianoModel::grand_211) size.top_hz *= 0.97;  // by its modes a soundboard is known
  file = bdsmtest::MadeLive(5U + static_cast<unsigned>(model), size).table().file();
  return file;
}

/// The first piano's in a file, removed at the end.
class BoardFile {
 public:
  BoardFile() { write(made_board()); }
  ~BoardFile() { file_.deleteFile(); }
  BoardFile(const BoardFile&) = delete;
  BoardFile& operator=(const BoardFile&) = delete;
  /// These bytes in place of what is there.
  void write(std::span<const std::byte> bytes) const {
    REQUIRE(file_.replaceWithData(bytes.data(), bytes.size()));
  }
  /// Where it is.
  [[nodiscard]] const juce::File& file() const noexcept { return file_; }

 private:
  /// A name no other file has.
  const juce::File file_ = juce::File::createTempFile("bdsmt");
};

/// The table in blocks of the full soundboard of which this piano's live one is a part, for this sample rate;
/// or, if not `ours`, of another soundboard. `metal`: the one that brings the metal in the bass.
inline std::vector<std::byte> made_full_board(double rate_hz = kRate, bool ours = true,
                                              PianoModel model = PianoModel::grand_211, bool metal = false) {
  std::vector<int> keys(static_cast<std::size_t>(PianoSpec::kKeys));
  std::iota(keys.begin(), keys.end(), PianoSpec::kLowestNote);
  const std::uint64_t seed = 5U + static_cast<unsigned>(model);
  std::vector<std::byte> file = bdsmtest::grand_full::full_board_for(keys, rate_hz, seed, model, metal);
  return ours ? bdsmtest::grand_full::of_one_board(std::move(file), made_board(model)) : file;
}
/// The movable microphones' files for this piano's board, made when they are first asked for; with `metal`
/// those that know of the metal in the bass.
inline const bdsmtest::MicBytes& made_mics(PianoModel model = PianoModel::grand_211, bool metal = false) {
  using Pair = std::unique_ptr<const bdsmtest::MicBytes>;
  static std::array<std::array<Pair, 2>, bdsm::kPianoModels> made;
  Pair& pair = made[static_cast<std::size_t>(model)][metal ? 1 : 0];
  if (pair == nullptr) pair = std::make_unique<const bdsmtest::MicBytes>(made_board(model), false, metal);
  return *pair;
}

/// A folder of a test's own, gone at the end.
class Folder {
 public:
  Folder() { REQUIRE(folder_.createDirectory().wasOk()); }
  ~Folder() { folder_.deleteRecursively(); }
  Folder(const Folder&) = delete;
  Folder& operator=(const Folder&) = delete;
  /// A file with these bytes in it, in the place of one of that name.
  void write(const char* name, std::span<const std::byte> bytes) const {
    REQUIRE(folder_.getChildFile(name).replaceWithData(bytes.data(), bytes.size()));
  }
  /// The pair of microphones' files for a soundboard, under a name of its own.
  void write_pair(const std::string& name, const bdsmtest::MicBytes& pair) const {
    write((name + "-microphones.bdsmt").c_str(), pair.board);
    write((name + "-microphones-open.bdsmt").c_str(), pair.air);
  }
  /// Where it is.
  [[nodiscard]] const juce::File& path() const noexcept { return folder_; }

 private:
  const juce::File folder_ = juce::File::createTempFile("files");
};

/// An instance not prepared yet, whose project asks for `soundboard`, without the metal in the bass, that has
/// the made-up live board and looks for all other files in `folder`. The board must outlive its prepares.
inline std::unique_ptr<Grand> with_folder(
    const SettingsFile& settings, const BoardFile& board, const Folder& folder,
    engine::piano::Soundboard soundboard = engine::piano::Soundboard::live) {
  auto p = make_grand(settings);
  p->set_live_board_file(board.file());
  p->set_board_folder(folder.path());
  p->set_mic_folder(folder.path());
  set_plain(param(*p, "soundboard"), static_cast<float>(soundboard));
  set_plain(param(*p, "metal"), 0.0F);
  set_plain(param(*p, "output_gain_db"), kQuietDb);
  return p;
}

/// The performance through a prepared instance, all channels of its outputs, one after the other in each
/// block.
inline std::vector<float> played(EngineProcessor& p) {
  std::vector<float> out;
  const int channels = p.getTotalNumOutputChannels();
  juce::AudioBuffer<float> buffer(channels, kBlock);
  for (int b = 0; b < kBlocks; ++b) {
    juce::MidiBuffer midi = midi_of(b);
    buffer.clear();
    p.processBlock(buffer, midi);
    for (int c = 0; c < channels; ++c)
      out.insert(out.end(), buffer.getReadPointer(c), buffer.getReadPointer(c) + kBlock);
  }
  return out;
}

/// The same from the engine alone, at `rate`, with these values of its parameters from the start (the
/// parameter `piano` says which one it is), on the live board whose table is in `board`, or on the simplified
/// one if that is empty, and in this tuning, or in that of its strings' tables for null.
inline std::vector<float> alone(double rate, const std::vector<std::pair<int, float>>& values,
                                std::span<const std::byte> board = {},
                                const bdsm::PianoTuning* tuning = nullptr) {
  GrandPiano engine;
  engine.use_live_board(board);
  engine.use_tuning(tuning);
  for (const auto& [index, value] : values) REQUIRE(engine.set_param(index, value));
  engine.use_dampers(engine.param(engine::piano::param::damper_strength_scale));  // as the plug-in does
  engine.use_piano(static_cast<PianoModel>(std::lround(engine.param(engine::piano::param::piano))));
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

/// The performance on this piano from the engine alone at `rate`, heard by these microphones, on its made-up
/// live board, or on the full one whose table is in `full` (with the metal in the bass if that brings it):
/// the main output's two channels in each block, then those of the microphones' own outputs `further`, 0 the
/// first. In this tuning, or in that of its strings' tables for null.
inline std::vector<float> alone_heard(const engine::MicRig& rig,
                                      std::initializer_list<std::size_t> further = {},
                                      std::span<const std::byte> full = {}, double rate = kRate,
                                      const bdsm::PianoTuning* tuning = nullptr,
                                      PianoModel model = PianoModel::grand_211) {
  GrandPiano engine;
  engine.use_piano(model);
  engine.use_live_board(made_board(model));
  engine.use_full_board(full);
  const bdsmtest::MicBytes& mics = made_mics(model, engine::FullGrand::brings_metal(full));
  engine.use_microphones(mics.board, mics.air);
  engine.use_tuning(tuning);
  engine.set_mic_rig(rig);
  REQUIRE(engine.set_param(engine::piano::param::output_gain_db, kQuietDb));
  REQUIRE(engine.prepare(rate, kBlock) == bdsm::Status::ok);
  REQUIRE(engine.microphones()->settle() == bdsm::Status::ok);
  std::vector<float> out;
  std::vector<std::array<float, kBlock>> channel(2 + 2 * further.size());
  engine::BlockBuffers io{.out_l = channel[0].data(), .out_r = channel[1].data()};
  std::size_t next = 2;
  for (const std::size_t j : further)
    io.further[j] = {channel[next].data(), channel[next + 1].data()}, next += 2;
  for (int b = 0; b < kBlocks; ++b) {
    for (const juce::MidiMessageMetadata m : midi_of(b))
      REQUIRE(engine.push_midi(m.data, m.numBytes, m.samplePosition));
    engine.process(io, kBlock);
    for (const std::array<float, kBlock>& c : channel) out.insert(out.end(), c.begin(), c.end());
  }
  return out;
}

/// The same samples, bit for bit, and not silence.
inline bool same_sound(const std::vector<float>& a, const std::vector<float>& b) {
  float loudest = 0.0F;
  for (const float x : a) loudest = std::max(loudest, std::fabs(x));
  return loudest > 0.01F && a.size() == b.size() &&
         std::memcmp(a.data(), b.data(), a.size() * sizeof(float)) == 0;
}

}  // namespace bdsm::plugin::test::grand
