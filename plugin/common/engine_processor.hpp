#pragma once
// -- Plugin / Engine processor: the processor every BDSM plug-in is, between a host and an engine -----------
// OBJECT:    EngineProcessor, a juce::AudioProcessor over an engine (bdsm/engine/engine.hpp) and the threads
//            that run its jobs (worker_pool.hpp): the C++ half of the plug-in template
//            (cmake/BdsmPlugin.cmake is the CMake half); PluginInfo, what a plug-in tells it about itself;
//            Processor<EngineT>, the processor with its engine and its pool in it, which a plug-in
//            instantiates.
// INVARIANT: it only translates: no plug-in code touches a sample; processBlock() allocates nothing, takes no
//            lock and makes no system call but those of ADR-0003 5.8 (one wake of the workers per block of
//            the engine; a render's pool may make a second) and one wake more for a second group of threads,
//            where the instrument has work for one (ADR-0012 6.2); a loaded state only sets host parameters;
//            the pool is built before the engine whose jobs run on it and goes after it.
// ENFORCED:  test: tests/plugin (test_plugin.cpp: parameters, buses, MIDI, state; test_plugin_pool.cpp: the
//            threads, the settings and the reports; test_plugin_realtime.cpp: every thread's allocations and
//            system calls in a block); RealtimeSanitizer in CI's plugins-rtsan job.
// SEE:       DESIGN.md "Plugin shell and hosts" and "Host automation"; ADR-0003 5.4 to 5.6 (the threads);
//            block_gate.hpp (how blocks are kept out); state.hpp (the state); juce_workgroup_traits.hpp (the
//            host's workgroups).
//
// What goes where:
//
//   host parameters  one per exposed entry of the engine's parameter table, under the entry's stable ID and
//                    version hint (juce::ParameterID); reserved entries get none
//   MIDI             raw MIDI 1.0 messages with their sample offsets (Engine::push_midi), so that the
//                    control layer can take over the decoding without a plug-in change; before them, at the
//                    block's first sample, what a hand has played in the plug-in's own window
//                    (hand_notes.hpp)
//   buses            stereo output; further stereo outputs, if the plug-in names any, each of them off until
//                    a host switches it on: the engine's further outputs (engine.hpp); an optional stereo
//                    sidechain input, disabled by default, passed to the engine as its sidechain; VST3 hosts
//                    see it as an auxiliary bus, as there is no main input
//   state            JSON, schema-versioned, with migrations (state.hpp)
//   threads          the host's prepares, releases and blocks go to a WorkerPool, which says how many
//                    participants each block of the engine may have; a timer on the message thread keeps
//                    its watch over the calling thread's class
//   memory           what the engine plays from is in the hands of the pool's keeper, which sees to it that
//                    the system leaves it in place: from a prepare for playing live until the release, or
//                    until a prepare for a render to a file
//
// Whose thread is whose. A host does not prepare, release or reset an instance while a block of it runs: that
// is its part of the bargain. JUCE's wrappers pass a call on that breaks it, and an instance prepares itself
// at times, while the host plays. So every block goes through a gate (block_gate.hpp), which prepareToPlay()
// and releaseResources() close: they wait for a block that is inside, and those that come meanwhile are
// silent. A reset goes through it as well, and has nothing to do where it finds it closed: whoever closes it
// leaves the engine silent anyway. Host parameters are JUCE's atomic objects: processBlock() reads each once
// per block and pushes the changed ones at offset 0 (host automation applies per block and the engine smooths
// it). So a host may load and save state from any thread while audio runs.
//
// The thread settings (thread_settings.hpp) are read at each prepare that is not on a real-time thread, from
// the environment and from a file of the user's, which the plug-in never writes:
//
//   macOS   ~/Library/Application Support/BDSM/<plug-in>.settings
//           (in a host that macOS keeps in a sandbox, ~ is the host's own container)
//   Linux   ~/.config/BDSM/<plug-in>.settings
//
// The file is JUCE's PropertiesFile: <PROPERTIES><VALUE name="threads" val="4"/></PROPERTIES>. The editor
// that will set it comes later; until then a user makes the folder and the file by hand. The entry
// threads_read says when `threads` is read, the other two, test_pool and pool_report, are for tests. What
// cannot be understood is passed over, and the log names it: JUCE's logger, which writes to the standard
// error output unless someone sets another.
//
// The timer. After a prepare it runs 50 times a second until a block has shown who calls, so that the workers
// are matched within a few blocks, and twice a second from then on. A host that never runs its message loop
// never fires it: its blocks on the real-time pool stay on one thread, with the same samples, and nothing
// reaches the log. The offline pool's workers need no timer.
//
// The setting read live (threads_read = live). The timer then looks at the file as well, about twice a
// second, and if its text has changed gives the pool the user's new choice, which holds from the next block
// on. Only `threads` is taken from it; the rest waits for the next prepare. The whole text is compared, not
// the file's date: JUCE knows that to a second only, in which a file may change twice. A file that cannot be
// read may be one that is being written: it changes nothing, and the log names it if it is still the same at
// the next look.
//
// What the instrument is built from. Some entries of the parameter table (ParamSpec::plan_time: the piano's
// soundboard) take hold only when the engine is prepared. A project saves them like any other, and a host
// shows them, but not for automation. When one has changed, the instance is prepared again, as the host would
// do it: the notes end, and it is silent for as long as the engine is built. A state that is loaded does that
// at once, so that a render that follows has the engine it asks for from its first block on; any other change
// waits for the timer's next look. Either leaves it to a later look if a block is inside the gate for longer
// than a moment (kMomentMs). choose_plan() is where a plug-in turns these entries into what its engine wants,
// before each prepare that is not on a real-time thread; if the engine then refuses, choose_simpler_plan()
// may offer it something it takes.
//
// What an engine may need besides. A plug-in may have threads of its own that work in its engine (the piano's
// microphones) and a part of its project that no host parameter holds. engine_goes() and engine_comes() stand
// round a prepare, so that such threads can leave the engine and come back; on_look() is the timer's, for
// whatever such a prepare had to leave undone; add_to_state() and take_from_state() are its share of a
// project, and wants_prepare() says when a part of that is something the engine is built from. on_block_end()
// is the audio thread's look at the engine after each block, for a window. between_prepares() is for whoever
// wants to tell the engine something off the audio thread, such as an editor or a thread of the plug-in's
// own: it never waits for a prepare that is under way, only a moment for somebody else who has a word with
// the engine. between_blocks() keeps the audio thread out as well.
//
// One lock, and nobody waits for JUCE's. The timer's lock, below, has the prepares, the releases and the
// looks of the timer come one after the other. JUCE's wrappers hold another one round every block, and the
// one for Audio Units prepares with that in hand, when a host turns to rendering offline; it then waits for
// whoever has the timer's. So nobody who has the timer's may wait for JUCE's, or both would wait for ever.
// That is why the gate is ours: JUCE's suspendProcessing() would take that lock. between_blocks() only tries
// to.
//
// JUCE's stopTimer() does not wait for a callback that is running, and a host may release or delete an
// instance on another thread than the message thread. So the timer is an object of its own (Watch): its
// callback holds a lock, under which the instance starts it, stops it and at the end lets go of it. The
// whole of a prepare holds it, too, so that the host's and the timer's own come one after the other; a
// callback that finds it held has nothing to look at yet, and leaves. A callback may even be about to begin
// when the instance goes, so on another thread the instance leaves the timer to the message thread to delete.

#include <atomic>
#include <chrono>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_data_structures/juce_data_structures.h>
#include <juce_events/juce_events.h>

#include "bdsm/config.hpp"
#include "bdsm/engine/engine.hpp"
#include "bdsm/engine/params.hpp"

#include "block_gate.hpp"
#include "hand_notes.hpp"
#include "juce_workgroup_traits.hpp"
#include "state.hpp"
#include "thread_settings.hpp"
#include "worker_pool.hpp"

namespace bdsm::plugin {

/// The folder of the user's that holds every plug-in's settings file: the project's short name.
inline constexpr const char* kSettingsFolder = "BDSM";

/// What a plugin target tells the processor about itself. Static data.
struct PluginInfo {
  std::string_view state_schema;  ///< the current state schema, e.g. "bdsm-piano-state/1"
  std::string_view scene;         ///< the built-in scene a state names
  bool sidechain = true;          ///< declare input bus 0, a stereo sidechain, disabled by default
  /// The names of its further stereo outputs, disabled by default, for the engine's (engine.hpp): at most
  /// kMostFurther.
  std::span<const char* const> further_outputs = {};
  /// How long it may still sound after the last note [s]: what a host renders on, or keeps calling it, for.
  /// Infinity: nobody can say, so the host should go on.
  double tail_s = 0.0;
  /// The prefix of its environment variables: "BDSM_PIANO" for BDSM_PIANO_THREADS and the rest. Empty: it
  /// reads none.
  std::string_view environment = {};
  std::span<const StateMigration> migrations = {};  ///< older schemas to the current one
};

/// The threads of an instance: a pool whose workers follow the host's workgroups.
using PluginPool = WorkerPool<PluginGroups>;

/// The processor (the overview). A plug-in is a Processor<EngineT>, below; hosts hold it by juce's base.
class EngineProcessor : public juce::AudioProcessor {
 public:
  EngineProcessor(const EngineProcessor&) = delete;
  EngineProcessor& operator=(const EngineProcessor&) = delete;
  EngineProcessor(EngineProcessor&&) = delete;
  EngineProcessor& operator=(EngineProcessor&&) = delete;
  /// Lets go of the timer, whose callback may be about to run (the overview).
  ~EngineProcessor() override;

  // -- juce::AudioProcessor ---------------------------------------------------------------------------------
  /// The plug-in's name, from its CMake target.
  const juce::String getName() const override;  // NOLINT(readability-const-return-type): JUCE's signature
  /// The settings read, the threads made, the engine built for the rate and bound to them, its memory kept in
  /// place if it is to play live; the timer started. A host calls it before it plays, and whenever its rate
  /// or its block changes. No block runs meanwhile.
  void prepareToPlay(double sample_rate_hz, int max_block) override;
  /// The threads and the timer stopped, and the system may have the engine's memory when it is short of it. A
  /// block after it, which hosts do send, plays on one thread.
  void releaseResources() override;
  /// Silence, and time from 0 again; parameters and threads stay. Nothing while the instance is being
  /// prepared.
  void reset() override;
  /// macOS: the host's audio workgroup is another one now; the workers follow at the next block.
  void audioWorkgroupContextChanged(const juce::AudioWorkgroup& workgroup) override;
  /// Stereo out, and the further outputs and the sidechain, where there are any, each off or stereo.
  bool isBusesLayoutSupported(const BusesLayout& layout) const override;
  /// One block of the host's: what has changed of the parameters, the MIDI, the samples.
  void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override;
  /// The same, and then silence: a bypassed instrument follows its keys, so that none hangs afterwards.
  void processBlockBypassed(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override;
  using juce::AudioProcessor::processBlock;          // the double overload (not supported)
  using juce::AudioProcessor::processBlockBypassed;  // likewise
  /// JUCE's own list of the parameters, until the plug-in has an editor of its own.
  juce::AudioProcessorEditor* createEditor() override;
  /// It has that one.
  bool hasEditor() const override { return true; }
  /// An instrument: MIDI in,
  bool acceptsMidi() const override { return true; }
  /// and none out.
  bool producesMidi() const override { return false; }
  /// PluginInfo::tail_s.
  double getTailLengthSeconds() const override { return info_.tail_s; }
  /// No programs, which JUCE wants said as one without a name.
  int getNumPrograms() override { return 1; }
  /// That one.
  int getCurrentProgram() override { return 0; }
  /// There is no other.
  void setCurrentProgram(int) override {}
  /// It has no name.
  const juce::String getProgramName(int) override { return {}; }  // NOLINT(readability-const-return-type)
  /// And takes none.
  void changeProgramName(int, const juce::String&) override {}
  /// state_json(), as the bytes a host keeps in its project.
  void getStateInformation(juce::MemoryBlock& dest) override;
  /// load_state_json() of such bytes; a state that does not load changes nothing.
  void setStateInformation(const void* data, int size) override;
  /// What only VST3 hosts are told: that the input bus is a sidechain.
  juce::VST3ClientExtensions* getVST3ClientExtensions() override { return &vst3_extensions_; }

  /// The state as JSON text (state.hpp).
  [[nodiscard]] juce::String state_json() const;
  /// Loads a state. False, with nothing changed, for text that is not a JSON object, a schema
  /// the migrations cannot bring to the current one, or "params" that is not an object. A
  /// parameter missing from the state takes its default, or what its table has for such a project
  /// (ParamSpec::absent); unknown IDs are ignored; "meta" is
  /// kept as it is. Each host parameter then holds its value exactly (a value it cannot hold,
  /// such as one between a stepped parameter's steps, becomes the nearest one it can), and
  /// one that holds it already is left alone: a saved state loads back bit for bit, and
  /// loading it again changes nothing.
  bool load_state_json(const juce::String& json);

  /// The host parameter of an engine parameter ID, or nullptr (a reserved or unknown ID).
  [[nodiscard]] juce::RangedAudioParameter* host_param(std::string_view id) const noexcept;
  /// What a hand plays in the window: the next block has it, unless that comes too late (hand_notes.hpp). The
  /// message thread.
  void play(const HandMessage& message) noexcept { hand_.send(message, juce::Time::getMillisecondCounter()); }
  /// The keys and the pedal that are down now, by the host's notes and the hand's. Any thread.
  [[nodiscard]] const KeysDown& keys_down() const noexcept { return keys_; }
  /// The engine, for tests and reports.
  [[nodiscard]] const bdsm::engine::Engine& engine() const noexcept { return engine_; }
  /// What the plug-in said of itself.
  [[nodiscard]] const PluginInfo& info() const noexcept { return info_; }

  // -- The threads ------------------------------------------------------------------------------------------

  /// What the timer does: the watch over the caller's class, the retired workgroups released, the settings
  /// looked at if they are read live, the log told of what has changed, and the instance prepared again if a
  /// parameter that it is built from has. On the message thread. True if a block has been called since the
  /// prepare, by a thread that still lives.
  bool watch_threads();
  /// The instance's threads now. Any thread but the audio thread.
  [[nodiscard]] PoolReport thread_report() const { return pool_.report(); }
  /// The settings read live are looked at no sooner than this after the last time [ms]: at each beat of the
  /// slow timer, and at one in twenty of the fast one's.
  static constexpr int kLookMs = 400;
  /// Reads the thread settings from `file` instead of the user's, from the next prepare on, with `look_ms` in
  /// kLookMs' place (tests).
  void set_settings_file(const juce::File& file, int look_ms = kLookMs) {
    settings_file_ = file;
    look_ms_ = static_cast<juce::uint32>(look_ms);
  }
  /// The timer's period now [ms]; 0: it does not run (tests).
  [[nodiscard]] int watch_period_ms() const noexcept;
  /// Blocks are silent now, since the instance is being prepared or stopped (tests).
  [[nodiscard]] bool keeps_blocks_out() const noexcept { return gate_.closed(); }
  /// Where the user's settings are.
  [[nodiscard]] static juce::PropertiesFile::Options settings_options();

 protected:
  /// `engine_ref` and `pool_ref` must outlive the processor (Processor<EngineT> below arranges it).
  EngineProcessor(bdsm::engine::Engine& engine_ref, PluginPool& pool_ref, const PluginInfo& plugin_info);

  /// The timer lets go of the instance, after a callback that may be running. The first thing in the
  /// destructor of every class whose functions or members a callback uses: a VST3 plug-in on Linux has a
  /// message thread of its own, so that the instance may be deleted while a callback prepares it. More than
  /// once does no harm.
  void end_watch();

  /// Binds the concrete engine's jobs to the pool it was just prepared for, and its work ahead to the second
  /// one, if there is one. Only the concrete type can: a job is compiled for its pool's way of waiting, which
  /// the pool's own type names.
  virtual Status bind_engine(PluginPool::Realtime& pool, PluginPool::Realtime* ahead) noexcept = 0;
  virtual Status bind_engine(PluginPool::Offline& pool, PluginPool::Offline* ahead) noexcept = 0;

  /// Before each prepare that is not on a real-time thread, nor at a rate that no engine takes: the engine
  /// told what to build itself from, by the parameters that say so (the overview). It may read files, and let
  /// go of those that the engine had until now. What the log should hear of it; empty: nothing.
  virtual std::string choose_plan() { return {}; }
  /// The engine has refused to be prepared like that. If it has been told something simpler instead, and is
  /// to be prepared once more: what the log should hear of it; empty: there is nothing simpler. Asked again
  /// for as long as the engine refuses.
  virtual std::string choose_simpler_plan() { return {}; }
  /// The engine is about to be prepared, and may lose everything it has: nobody but the preparing thread may
  /// be in it until engine_comes(). Not called where the engine keeps all of it, which is on a real-time
  /// thread at the rate it has.
  virtual void engine_goes() {}
  /// It has been prepared, and no block has been played yet. `ordinary`: not on a real-time thread, so there
  /// is time.
  virtual void engine_comes(bool /*ordinary*/) {}
  /// The timer's look, on the message thread, while no prepare is under way.
  virtual void on_look() {}
  /// Something that the engine is built from has changed and no parameter says so, such as a part of a
  /// project that has just been loaded: the instance is to be prepared again as for a parameter of that kind
  /// (the overview's "What the instrument is built from"). Asked where those are looked at, under the timer's
  /// lock.
  [[nodiscard]] virtual bool wants_prepare() { return false; }
  /// On the audio thread, once the engine has played all `samples` of a block and before anybody measures how
  /// long it took: a look at the engine, for a window. It is a part of the block: it does not allocate, nor
  /// wait for anybody but the engine's own threads, and what it takes the block takes longer.
  virtual void on_block_end(int /*samples*/) noexcept {}
  /// What the project keeps besides the parameters, added to a state that is being saved. Any thread, while
  /// blocks run.
  virtual void add_to_state(juce::DynamicObject& /*state*/) const {}
  /// And read from one that is loaded, whatever it holds: what is missing is as in a new project.
  virtual void take_from_state(const juce::DynamicObject& /*state*/) {}
  /// f(), while no prepare and no look of the timer runs; false, and nothing done, if a prepare does, or if
  /// anybody else keeps the engine for longer than kMomentMs. Any thread but the audio thread.
  template <class F>
  bool between_prepares(F&& f) {
    std::unique_lock<std::recursive_mutex> lock(watch_->mutex, std::try_to_lock);
    for (int ms = 0; !lock.owns_lock() && ms < kMomentMs; ++ms) {
      if (preparing_.load(std::memory_order_relaxed)) return false;  // that may take seconds
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
      (void)lock.try_lock();
    }
    if (!lock.owns_lock()) return false;
    std::forward<F>(f)();
    return true;
  }
  /// How long between_prepares() waits for others who have a word with the engine, and a prepare of the
  /// instance's own for a block that is inside the gate [ms].
  static constexpr int kMomentMs = 50;
  /// The same, while no block runs either; false also if one does. A block that comes meanwhile through one
  /// of JUCE's wrappers waits for f(), so that has to be a matter of milliseconds.
  template <class F>
  bool between_blocks(F&& f) {
    bool done = false;
    (void)between_prepares([&] {
      // The wrappers' lock: with it in hand the next block waits a moment, where the gate alone would silence
      // it and lose its notes. It is tried, and never waited for (the overview).
      const juce::ScopedTryLock wrappers(getCallbackLock());
      if (!wrappers.isLocked()) return;
      const BlockGate::Closed no_blocks(gate_, std::chrono::milliseconds(0));  // nor any other caller's
      if (!no_blocks) return;
      std::forward<F>(f)();
      done = true;
    });
    return done;
  }
  /// The sample rate of the prepare that is under way, or of the last one [Hz]; 0 before the first and after
  /// a release. Under the timer's lock.
  [[nodiscard]] double rate_hz() const noexcept { return rate_hz_; }
  /// The file of the thread settings: the user's, or set_settings_file()'s.
  [[nodiscard]] juce::File settings_path() const;
  /// The text of one of the environment's variables (`what`: "_THREADS"), empty for none.
  [[nodiscard]] std::string environment(const char* what) const;
  /// The value of a host parameter in the engine's units, by its ID; 0 for one there is not.
  [[nodiscard]] float value_of(std::string_view id) const noexcept;

 private:
  /// A host parameter, the engine's entry it stands for, and what the engine was last told.
  struct HostParam {
    const bdsm::engine::ParamSpec* spec = nullptr;
    int index = -1;                               // into engine_.params()
    juce::RangedAudioParameter* param = nullptr;  // owned by juce::AudioProcessor
    juce::AudioParameterFloat* as_float = nullptr;
    juce::AudioParameterBool* as_bool = nullptr;
    juce::AudioParameterChoice* as_choice = nullptr;
    float sent = 0.0F;     ///< the value last handed to the engine (audio thread and prepare only)
    float planned = 0.0F;  ///< the value at the last prepare that read it (under the timer's lock)
  };
  /// The timer (the overview): it calls watch() for as long as the instance is there.
  struct Watch final : juce::Timer {
    /// `p`'s; not running yet.
    explicit Watch(EngineProcessor& p) noexcept : owner(&p) {}
    /// JUCE's, on the message thread: watch(), if the instance is still there and wants it.
    void timerCallback() override;
    /// Held by a callback, and by the instance as it prepares, stops or lets go. A callback may prepare.
    std::recursive_mutex mutex;
    EngineProcessor* owner;  ///< null: the instance has gone
  };
  /// No main audio input: input bus 0, when there is one, is the sidechain, so JUCE's VST3
  /// wrapper declares it kAux (the VST3 SDK's sidechain bus type), not kMain.
  struct Vst3Extensions final : juce::VST3ClientExtensions {
    /// It has none.
    bool getPluginHasMainInput() const override { return false; }
  };

  /// Stereo out, and the further outputs and the sidechain if the plug-in has any.
  [[nodiscard]] static BusesProperties buses_for(const PluginInfo& plugin_info);
  /// Where the engine finds the channels of a host's block.
  [[nodiscard]] bdsm::engine::BlockBuffers buffers_in(juce::AudioBuffer<float>& block) const noexcept;
  /// The parameter's value in the engine's units, as the host has it now.
  [[nodiscard]] static float plain_value(const HostParam& h) noexcept;
  /// Every parameter that is not what the engine was last told, to the engine.
  void push_changed_params() noexcept;
  /// What a hand has played in the window since the last block, to the engine.
  void push_hand_notes() noexcept;
  /// One call of the engine, samples [from, to) of the host's block, with the participants the pool gives it.
  void render(const bdsm::engine::BlockBuffers& io, int from, int to) noexcept;
  /// watch_threads(), the timer's lock held.
  bool watch();
  /// The instance prepared once more, as it was last time, if a parameter that the engine is built from is
  /// not what it was then, or if wants_prepare() says so. Nothing on a real-time thread, after a release, or
  /// while a block is inside for longer than kMomentMs: the timer's next look asks again.
  void renew_plan();
  /// The thread settings now, from the environment and the file.
  [[nodiscard]] ThreadSettings read_settings() const;
  /// The settings read live (the overview): what this look could not make sense of, for the log.
  std::string look_at_settings();

  bdsm::engine::Engine& engine_;                                   ///< Processor<EngineT>'s engine
  PluginPool& pool_;                                               ///< and its pool
  std::optional<juce::File> settings_file_;                        ///< set_settings_file(); none: the user's
  std::shared_ptr<Watch> watch_ = std::make_shared<Watch>(*this);  ///< the timer
  std::atomic<bool> preparing_{false};  ///< whoever has the timer's lock prepares the instance
  BlockGate gate_;                      ///< every block goes through it
  // Under the timer's lock: the message thread's, but for a prepare, which may be another's.
  PoolReport told_;                       ///< the report the log last spoke of
  bool live_ = false;                     ///< the last prepare's settings are read live
  juce::String seen_text_;                ///< the file, as the instance last acted on it
  std::optional<juce::String> odd_text_;  ///< and as it was at the last look, if it could not be read then
  juce::uint32 looked_ms_ = 0;            ///< when that was
  juce::uint32 look_ms_ = kLookMs;        ///< and how long until the next one: set_settings_file()
  double rate_hz_ = 0.0;                  ///< the last prepare's sample rate; 0: none yet, or released
  int max_block_ = 0;                     ///< and its longest block
  const PluginInfo info_;                 ///< what the plug-in says of itself
  std::vector<HostParam> host_params_;    ///< filled by the constructor, never resized after
  HandNotes hand_;                        ///< from the window to the audio thread
  KeysDown keys_;                         ///< and back
  mutable std::mutex meta_mutex_;         ///< state threads only; the audio thread never takes it
  juce::var meta_;                        ///< the "meta" object of the last loaded state
  Vst3Extensions vst3_extensions_;
};

/// Holds the pool as Processor's first base: built before the engine, whose jobs are bound to it, and gone
/// after it (an engine's jobs wait for the pool's workers as they go).
struct PoolStorage {
  PluginPool stored_pool{};  ///< the pool
};

/// Holds the concrete engine as Processor's second base, so that it is built before EngineProcessor (which
/// reads its parameter table) and destroyed after it. Engine's destructor is protected and non-virtual: an
/// engine is always owned by its concrete type.
template <class EngineT>
struct EngineStorage {
  EngineT stored_engine{};  ///< the engine
};

/// The processor a plugin target instantiates: EngineProcessor over an engine of type EngineT, which has a
/// bind_executor<Wait>(executor) for its jobs (as StubPiano does), and a bind_ahead<Wait>(executor) if it has
/// work for a second group of threads (Engine::threads_ahead()).
template <class EngineT>
class Processor : private PoolStorage, private EngineStorage<EngineT>, public EngineProcessor {
 public:
  /// The pool, the engine and the processor over both, in this order.
  explicit Processor(const PluginInfo& plugin_info)
      : PoolStorage{},
        EngineStorage<EngineT>{},
        EngineProcessor(this->stored_engine, this->stored_pool, plugin_info) {}
  /// The timer first: a callback may be binding the jobs, by the functions below.
  ~Processor() override { this->end_watch(); }

  /// The engine itself, for tests.
  [[nodiscard]] EngineT& concrete_engine() noexcept { return this->stored_engine; }
  /// And the pool.
  [[nodiscard]] PluginPool& pool() noexcept { return this->stored_pool; }

 private:
  /// bind(), for a live host's pools
  Status bind_engine(PluginPool::Realtime& pool, PluginPool::Realtime* ahead) noexcept override {
    return bind(pool, ahead);
  }
  /// and for a render's.
  Status bind_engine(PluginPool::Offline& pool, PluginPool::Offline* ahead) noexcept override {
    return bind(pool, ahead);
  }
  /// The jobs, bound to `pool` under its own wait policy, and the work ahead to `ahead`, null for none.
  template <class Pool>
  Status bind(Pool& pool, Pool* ahead) noexcept {
    using Wait = typename Pool::Wait;
    if (const Status s = this->stored_engine.template bind_executor<Wait>(pool); s != Status::ok) return s;
    if constexpr (requires(EngineT& e, Pool& p) { e.template bind_ahead<Wait>(p); }) {
      return ahead == nullptr ? Status::ok : this->stored_engine.template bind_ahead<Wait>(*ahead);
    } else {
      return ahead == nullptr ? Status::ok : Status::invalid_argument;  // it asked for none
    }
  }
};

}  // namespace bdsm::plugin
