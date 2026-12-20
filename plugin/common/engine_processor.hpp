#pragma once
// EngineProcessor: the processor every PM plugin derives from, the C++ half of the plugin
// template (cmake/PmPlugin.cmake is the CMake half). It only translates, as DESIGN.md asks
// ("Plugin shell and hosts"): host parameters and MIDI go into the engine facade's event
// queue (pm/engine/engine.hpp), the facade renders into the buses, and no plugin code
// touches a sample.
//
//   host parameters  one per exposed entry of the engine's parameter table, under the entry's
//                    stable ID and version hint (juce::ParameterID); reserved entries get none
//   MIDI             raw MIDI 1.0 messages with their sample offsets (Engine::push_midi), so
//                    the control layer can take over the decoding without a plugin change
//   buses            stereo output; an optional stereo sidechain input, disabled by default
//                    (spec map B28), passed to the engine as its sidechain; VST3 hosts see
//                    it as an auxiliary (sidechain) bus, kAux, as there is no main input
//   state            JSON, schema-versioned, with migrations (state.hpp, spec map B27)
//
// Threads. The engine is used only by prepareToPlay(), releaseResources() and reset(), which
// hosts never call while processBlock() runs, and by processBlock() itself. Host parameters
// are JUCE's atomic parameter objects: processBlock() reads each once per block and pushes
// the changed ones at offset 0 (host automation applies per block and the engine smooths it;
// DESIGN.md "Host automation"). Loading a state only sets host parameters (it never changes
// topology at M3), so hosts may load and save state from any thread while audio runs.
//
// Real time: processBlock() allocates nothing, takes no lock and makes no system call.
// tests/plugin checks it with an allocation hook and, in the rtsan build, RealtimeSanitizer.

#include <cstdint>
#include <mutex>
#include <span>
#include <string_view>
#include <vector>

#include <juce_audio_processors/juce_audio_processors.h>

#include "pm/engine/engine.hpp"
#include "pm/engine/params.hpp"

#include "state.hpp"

namespace pm::plugin {

/// What a plugin target tells the processor about itself. Static data.
struct PluginInfo {
  std::string_view state_schema;  ///< the current state schema, e.g. "pm-piano-state/1"
  std::string_view scene;         ///< the built-in scene a state names
  bool sidechain = true;          ///< declare input bus 0, a stereo sidechain, disabled by default
  std::span<const StateMigration> migrations = {};  ///< older schemas to the current one
};

class EngineProcessor : public juce::AudioProcessor {
 public:
  EngineProcessor(const EngineProcessor&) = delete;
  EngineProcessor& operator=(const EngineProcessor&) = delete;
  EngineProcessor(EngineProcessor&&) = delete;
  EngineProcessor& operator=(EngineProcessor&&) = delete;
  ~EngineProcessor() override = default;

  // juce::AudioProcessor
  const juce::String getName() const override;  // NOLINT(readability-const-return-type): JUCE's signature
  void prepareToPlay(double sample_rate_hz, int max_block) override;
  void releaseResources() override {}
  void reset() override;
  bool isBusesLayoutSupported(const BusesLayout& layout) const override;
  void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override;
  void processBlockBypassed(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override;
  using juce::AudioProcessor::processBlock;          // the double overload (not supported)
  using juce::AudioProcessor::processBlockBypassed;  // likewise
  juce::AudioProcessorEditor* createEditor() override;
  bool hasEditor() const override { return true; }
  bool acceptsMidi() const override { return true; }
  bool producesMidi() const override { return false; }
  double getTailLengthSeconds() const override { return 0.0; }
  int getNumPrograms() override { return 1; }
  int getCurrentProgram() override { return 0; }
  void setCurrentProgram(int) override {}
  const juce::String getProgramName(int) override { return {}; }  // NOLINT(readability-const-return-type)
  void changeProgramName(int, const juce::String&) override {}
  void getStateInformation(juce::MemoryBlock& dest) override;
  void setStateInformation(const void* data, int size) override;
  juce::VST3ClientExtensions* getVST3ClientExtensions() override { return &vst3_extensions_; }

  /// The state as JSON text (state.hpp).
  [[nodiscard]] juce::String state_json() const;
  /// Loads a state. False, with nothing changed, for text that is not a JSON object, a schema
  /// the migrations cannot bring to the current one, or "params" that is not an object. A
  /// parameter missing from the state takes its default; unknown IDs are ignored; "meta" is
  /// kept as it is. Each host parameter then holds its value exactly (a value it cannot hold,
  /// such as one between a stepped parameter's steps, becomes the nearest one it can), and
  /// one that holds it already is left alone: a saved state loads back bit for bit, and
  /// loading it again changes nothing.
  bool load_state_json(const juce::String& json);

  /// The host parameter of an engine parameter ID, or nullptr (a reserved or unknown ID).
  [[nodiscard]] juce::RangedAudioParameter* host_param(std::string_view id) const noexcept;
  [[nodiscard]] const pm::engine::Engine& engine() const noexcept { return engine_; }
  [[nodiscard]] const PluginInfo& info() const noexcept { return info_; }

 protected:
  /// `engine` must outlive the processor (Processor<EngineT> below arranges it).
  EngineProcessor(pm::engine::Engine& engine_ref, const PluginInfo& plugin_info);

 private:
  struct HostParam {
    const pm::engine::ParamSpec* spec = nullptr;
    int index = -1;                               // into engine_.params()
    juce::RangedAudioParameter* param = nullptr;  // owned by juce::AudioProcessor
    juce::AudioParameterFloat* as_float = nullptr;
    juce::AudioParameterBool* as_bool = nullptr;
    juce::AudioParameterChoice* as_choice = nullptr;
    float sent = 0.0F;  ///< the value last handed to the engine (audio thread and prepare only)
  };
  struct Channels {
    const float* in_l = nullptr;
    const float* in_r = nullptr;
    float* out_l = nullptr;
    float* out_r = nullptr;
  };
  /// No main audio input: input bus 0, when there is one, is the sidechain, so JUCE's VST3
  /// wrapper declares it kAux (the VST3 SDK's sidechain bus type), not kMain.
  struct Vst3Extensions final : juce::VST3ClientExtensions {
    bool getPluginHasMainInput() const override { return false; }
  };

  [[nodiscard]] static BusesProperties buses_for(const PluginInfo& plugin_info);
  [[nodiscard]] static float plain_value(const HostParam& h) noexcept;
  void push_changed_params() noexcept;
  void render(const Channels& io, int from, int to) noexcept;

  pm::engine::Engine& engine_;
  const PluginInfo info_;
  std::vector<HostParam> host_params_;  ///< filled by the constructor, never resized after
  mutable std::mutex meta_mutex_;       ///< state threads only; the audio thread never takes it
  juce::var meta_;                      ///< the "meta" object of the last loaded state
  Vst3Extensions vst3_extensions_;
};

/// Holds the concrete engine as Processor's first base, so it is built before EngineProcessor
/// (which reads its parameter table) and destroyed after it. Engine's destructor is protected
/// and non-virtual: an engine is always owned by its concrete type.
template <class EngineT>
struct EngineStorage {
  EngineT stored_engine{};
};

/// The processor a plugin target instantiates: EngineProcessor over an engine of type EngineT.
template <class EngineT>
class Processor final : private EngineStorage<EngineT>, public EngineProcessor {
 public:
  explicit Processor(const PluginInfo& plugin_info)
      : EngineStorage<EngineT>{}, EngineProcessor(this->stored_engine, plugin_info) {}
};

}  // namespace pm::plugin
