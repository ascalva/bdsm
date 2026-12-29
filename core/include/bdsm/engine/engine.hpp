#pragma once
// -- Engine / Engine: the one interface a front end drives an instrument through ----------------------------
// OBJECT:    Engine, the facade between a front end (the plugin, a renderer, a test) and an instrument
//            (a class derived from it): the queue of parameter changes and MIDI messages, each at its
//            sample; the split of a block into sub-blocks at those events and at the control ticks; the
//            block's threads, an executor's block opened around the sub-blocks for a chosen number of
//            participants (this thread and some of the executor's workers); and the safety limiter on both
//            outputs. MidiMessage, a message as an instrument gets it.
// INVARIANT: the output is the same, bit for bit, however the host splits the stream into blocks, if the
//            events sit at the same absolute samples, and whatever the number of participants (the
//            instrument's part of that is its jobs' own rule: rt/job.hpp); an event acts at its sample,
//            events at one sample in push order; a control tick comes before every sample whose absolute
//            index is a multiple of kControlPeriod; the executor's block is opened at most once per
//            process(), closed in the same call, and never opened for an instrument without jobs, for no
//            samples or before prepare(); what the audio thread calls is BDSM_NONBLOCKING and allocates
//            nothing.
// ENFORCED:  test: test_engine.cpp (the "B24 ..." cases: events, ticks, splits and looking ahead; "Engine
//            ..." the queue, the refusals and the executor's block, on a recording executor),
//            test_engine_jobs.cpp
//            (the same bits with an instrument's jobs on the real pools at every count; one wake per
//            block; the probe from block one), test_realtime.cpp's "T5 ... the engine facade" (no
//            allocation); the mutant W14, a block never closed (scripts/mutants); static: BDSM_NONBLOCKING,
//            by -Wfunction-effects: an error in the tests (this header and the instruments' hooks) and in
//            CI's builds (engine.cpp too); and RealtimeSanitizer in CI's rtsan jobs. Convention: one
//            thread at a time drives an engine.
// SEE:       DESIGN.md "Host automation"; ADR-0003 5.2 (the executor's interface, prepare()'s signature) and
//            5.5 (threads on demand); params.hpp (the parameter table); safety_limiter.hpp; rt/executor.hpp
//            and rt/job.hpp (blocks and jobs); rt/memory_keeper.hpp (memory that rests); stub_piano.hpp (an
//            instrument with a job); grand_piano.hpp (the piano).
//
// A front end's calls, in order:
//
//   off the audio thread:  prepare(sample_rate_hz, max_block[, &executor[, &ahead]])
//                          the instrument's bind_executor<Wait>(executor), if it has jobs (below), and its
//                          bind_ahead<Wait>(ahead), if it has work ahead (below)
//                          keep_memory(&keeper), before that or after it, for a performance (below)
//   audio thread, per block:
//     set_participants(count, rule)              the block's participants, at most or exactly
//     set_participants_ahead(count)              and those of the second group, at most
//     set_param(index or ID, value, offset)...   host parameters (params(), by stable string ID)
//     push_midi(bytes, size, offset)...          raw MIDI 1.0 messages
//     process([in_l, in_r,] out_l, out_r, n)     or process(buffers, n), with further outputs
//
// Output path. The instrument renders, then the safety limiter runs on each output channel: the identity at
// or below its knee (-1 dBFS), a smooth curve up to its ceiling (0 dBFS), NaN to 0, no lookahead and no
// memory. So the plugin and every render through the facade get it, and the plugin does no DSP of its own.
//
// Further outputs. Besides the main output an instrument may fill up to kMostFurther other stereo ones: the
// piano has its microphones there, as they are before the mix. A host that wants one gives process() its two
// buffers (BlockBuffers). They are cleared at the block's beginning, so whatever the instrument does not fill
// is silence, and in render() the instrument asks for the place of a sub-block's samples in them: further().
// The limiter runs on them as well. As they are cleared before anything is read, they must not lie in the
// sidechain's buffers, where the main output's may.
//
// Sample format. The buffers are float, the hosts' format (JUCE's float buffers pass through unchanged), and
// they are the edge of the audio path. Behind them an instrument computes in double (StubPiano always; one
// built on the core's banks in bdsm::sample_t, double unless this is the float configuration, BDSM_FLOAT): it
// widens the sidechain where it reads it and rounds each output sample to float once, where it writes it.
// The limiter then works on those float samples in place, its curve in double. No buffer is converted or
// allocated.
//
// Events. Parameter changes and MIDI messages are events in one queue (DESIGN.md: "host parameters and MIDI
// go into the core's control queue"), each with a sample offset into the next process() block. The plugin
// pushes its parameter changes at offset 0 (host automation need not be sample-accurate, DESIGN.md "Host
// automation"); a renderer or a host with sample-accurate automation passes the exact offset.
//
// Timing. Time is the absolute sample count since prepare() or reset().
//   - An event pushed with offset k takes effect before sample k of the next process() block; events at one
//     sample apply in push order, whatever order their offsets came in.
//   - A control tick (on_control_tick) runs before every sample whose absolute index is a multiple of
//     kControlPeriod, after the events at that sample. A block that ends on a tick leaves the tick to the
//     next block, after that block's events at offset 0.
//   - An event with an offset >= n takes effect after the block's last sample: at the start of the next
//     block, before that block's own events. A block of n = 0 applies its events at sample_time() and
//     leaves the tick to the next block.
// So the output does not depend on the blocks, if the events sit at the same absolute samples.
//
// Looking ahead. All events of a block are there before its first sample. An instrument that does better with
// many samples at once can play them in its first render() and hand them out in the next ones. There it asks
// for how long nothing but messages comes (only_messages_for()), and which messages these are
// (messages_within()). A parameter that changes ends the way, for it may concern anything. The hooks are
// called all the same, each at its sample.
//
// Threads. An instrument may share the work of a sub-block among several threads: a job (rt/job.hpp). The
// threads are the front end's, an executor (rt/executor.hpp: a pool of workers), which it hands over at
// prepare(). The facade's part is the executor's block:
//
//   process(n), on the audio thread
//     choose P, the block's participants          this thread and P - 1 workers
//     executor.begin_block(id, P)                 may wake its workers, once, if P > 1
//     ahead.begin_block(id, Q)                    the second group's likewise, if there is one (below)
//     per sub-block: events, tick, render()       the instrument's jobs, each for at most P
//     executor.end_block(), ahead.end_block()     the workers may sleep again
//     the safety limiter on both outputs
//
// How P is chosen. The front end says at most how many (set_participants(count)): its preference, and what
// its safety rules allow just now. Below that the instrument says how many this block needs, by the work it
// predicts from what sounds (on_block_participants), so that a light block runs on the audio thread alone
// and wakes nobody: threads on demand (ADR-0003 5.5). Or the front end says exactly how many
// (Count::exactly): a number the user fixed, or a test's; light blocks get it too. The executor's maximum
// bounds both. No choice changes a sample of the output, only how long the block takes. The count is what the
// block is opened for, not a promise of threads: a worker that is not ready, rests or is over the pool's
// budget stays away, and the job goes on without it.
//
// An instrument whose jobs are not bound (or that has none, or with no executor) renders on the calling
// thread and never touches the executor, so nobody is woken for it. Binding is the concrete instrument's: a
// job is compiled for its executor's wait policy, a template parameter that the core cannot name (the pools
// live outside it), so the front end calls the instrument's bind_executor<Wait>(executor) right after
// prepare(), through the concrete type.
//
// Should the executor refuse the block (its last one is still open: a bug somewhere), the block runs with one
// participant and is counted (refused_blocks()): slower, never silent, the same bits. The facade closes only
// what it opened, so the next blocks are refused too until that one is closed by whoever left it open.
//
// The second group of threads. Some work is not due with the present samples but a little later, such as how
// a soundboard will move in its next few samples (rt/ahead_job.hpp). An instrument may have that done by an
// executor of its own, `ahead`, whose threads sit on other cores and go on with it while the first group
// shares the samples; a round of it may last over a block's end. The front end hands this executor over at
// prepare() as well, says how many threads it is worth having (threads_ahead()), and how many a block may
// have (set_participants_ahead()). The facade opens a block on it behind the first group's: macOS gives the
// cores away in the order of waking, and the samples that are due now go first (ADR-0012 6.2). That is a
// second wake in a block. Whoever comes late to this work, or not at all, changes no sample: the audio thread
// then does it itself, and takes longer.
//
// Memory that rests. What nobody reads for half a minute the system may take away, and a key that is struck
// after a rest then waits for it (rt/memory_keeper.hpp). A front end that plays live brings somebody who
// keeps the instrument's memory in place, and says so with keep_memory(). A render has no need of it: it may
// wait.
//
// An instrument derives from Engine and implements the protected hooks. The facade calls them per event, per
// control tick, per block and per sub-block (1 to kControlPeriod samples), never per sample. The raw MIDI
// goes to on_midi() unchanged, so the control layer's decoder can take it over later without any change to
// the plugin.
//
// Not here: the instruments (stub_piano.hpp, grand_piano.hpp); the pools and who may run how many workers
// (pools/, the plugin); any DSP but the limiter's call.

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <string_view>

#include "bdsm/config.hpp"
#include "bdsm/engine/params.hpp"
#include "bdsm/output/safety_limiter.hpp"
#include "bdsm/rt/executor.hpp"
#include "bdsm/rt/memory_keeper.hpp"

namespace bdsm::engine {

/// One raw MIDI 1.0 message (1-3 bytes; SysEx is not taken) with its offset in the block.
struct MidiMessage {
  std::uint32_t offset = 0;             ///< samples from the start of the block passed to process()
  std::uint8_t size = 0;                ///< its bytes, 1-3
  std::array<std::uint8_t, 3> bytes{};  ///< the status byte, then the data bytes
};

/// The most stereo outputs that an instrument may fill besides the main one (the overview).
inline constexpr int kMostFurther = 4;

/// The buffers of one block, as many samples in each as process() is told. Null: there is none, or nobody
/// wants it.
struct BlockBuffers {
  const float* in_l = nullptr;  ///< the sidechain's left channel
  const float* in_r = nullptr;  ///< and its right one
  float* out_l = nullptr;       ///< the main output's left channel
  float* out_r = nullptr;       ///< and its right one
  /// The further outputs', each one's left channel and its right one.
  std::array<std::array<float*, 2>, kMostFurther> further{};

  /// The same buffers from sample `by` on.
  [[nodiscard]] BlockBuffers from(int by) const noexcept BDSM_NONBLOCKING {
    BlockBuffers b = *this;
    if (in_l != nullptr) b.in_l += by;
    if (in_r != nullptr) b.in_r += by;
    if (out_l != nullptr) b.out_l += by;
    if (out_r != nullptr) b.out_r += by;
    for (auto& pair : b.further)
      for (float*& channel : pair)
        if (channel != nullptr) channel += by;
    return b;
  }
};

/// An instrument behind the facade (the overview). One per instance of the plugin, a render or a test; its
/// owner holds the concrete type and never deletes it as an Engine; not copyable. One thread at a time calls
/// it, prepare() never while process() runs; set_participants() alone may come from any thread.
class Engine {
 public:
  /// Events (MIDI and parameter changes) one block can queue. A push past it is refused and counted in
  /// dropped_events(); the caller can process() up to the event's offset and push it again at offset 0 of
  /// the rest of the block.
  static constexpr int kMaxEventsPerBlock = 1024;
  /// The highest sample rate prepare() takes.
  static constexpr double kMaxSampleRateHz = 768000.0;
  /// Whether prepare() takes this one: above 0, no higher than that, and a number.
  [[nodiscard]] static constexpr bool takes_rate(double sample_rate_hz) noexcept {
    return sample_rate_hz > 0.0 && sample_rate_hz <= kMaxSampleRateHz;
  }

  /// How set_participants() means its count.
  enum class Count : std::uint8_t {
    at_most,  ///< a ceiling: below it each block gets what the instrument predicts it needs
    exactly,  ///< the number itself, for light blocks too
  };

  /// Not copyable: an instrument holds its playing state, and the threads that run its jobs hold its address.
  Engine(const Engine&) = delete;
  Engine& operator=(const Engine&) = delete;
  Engine(Engine&&) = delete;
  Engine& operator=(Engine&&) = delete;

  // -- The parameter table ----------------------------------------------------------------------------------

  /// The instrument's parameter table: exposed and reserved entries (params.hpp).
  [[nodiscard]] std::span<const ParamSpec> params() const noexcept { return params_; }
  /// Index of the entry with this stable ID in params(), or -1.
  [[nodiscard]] int find_param(std::string_view id) const noexcept { return engine::find_param(params_, id); }

  // -- Off the audio thread ---------------------------------------------------------------------------------

  /// Off the audio thread, never concurrently with process(). Rebuilds for this rate, resets the playing
  /// state, the sample count and the limiter's statistics, drops queued MIDI, and keeps the parameter values
  /// (queued changes included), the limiter's knee and ceiling, and set_participants()'s choice.
  /// takes_rate(sample_rate_hz) must hold, and max_block (the largest n a process() call is expected to
  /// take; any n still works) be >= 0: invalid_argument otherwise, and the instrument stays as it is, with
  /// everything that it reads. On any failure the engine renders silence until a prepare() succeeds.
  ///
  /// `executor`: whose workers may share the instrument's work, null for none (serial). The instrument sizes
  /// its jobs for executor->max_participants() here, and waits until no worker of the executor before is
  /// inside one; jobs run on it once the instrument's bind_executor has bound them (the overview), until the
  /// next prepare(). It must outlive the engine, or the next prepare() that succeeds; and no other engine may
  /// be processing on it at the same time (rt/executor.hpp: one caller per executor).
  ///
  /// `ahead`: the same for the second group of threads (the overview), null for none; another one than
  /// `executor`. The instrument then does that work on the calling thread.
  Status prepare(double sample_rate_hz, int max_block, rt::Executor* executor = nullptr,
                 rt::Executor* ahead = nullptr) noexcept;
  /// How many workers of a second group the instrument has work for, as the next prepare() will build it; 0:
  /// none. A front end asks before that prepare().
  [[nodiscard]] virtual int threads_ahead() const noexcept { return 0; }
  /// The fewest participants of a block with which the instrument can keep up with a live host, as the next
  /// prepare() will build it, on a machine that can play it at all; 1: the calling thread alone. A front end
  /// that gives a block fewer threads for a while, because a worker was held up, goes no lower: an instrument
  /// that needs its threads would be late in every block then, and not only in the one. Asked before that
  /// prepare() too.
  [[nodiscard]] virtual int threads_needed() const noexcept { return 1; }
  /// The participants that the instrument goes best with, as the next prepare() will build it, where the
  /// cores of one cluster are not the right number; for more than these it has no use. 0: as many as one
  /// cluster has, as for most, since threads that share a cache hand work over fastest, and more if a user
  /// wants them. A front end goes by it as far as the machine has the cores, and no further whoever asks. No
  /// fewer than threads_needed(), unless it is 0. Asked before that prepare() too.
  [[nodiscard]] virtual int threads_best() const noexcept { return 0; }
  /// The last prepare() succeeded.
  [[nodiscard]] bool prepared() const noexcept { return prepared_; }
  /// The sample rate of the last prepare() whose arguments were accepted; 0 before the first.
  [[nodiscard]] double sample_rate_hz() const noexcept { return sample_rate_hz_; }
  /// And its max_block.
  [[nodiscard]] int max_block() const noexcept { return max_block_; }

  /// Off the audio thread, never concurrently with process(): from now on, and through every later prepare(),
  /// `keeper` keeps in place what the instrument plays from (the overview's "Memory that rests"); null, as at
  /// first: nobody does. It must outlive the engine, or the next call with another one. It changes no sample.
  /// The default does nothing: an instrument whose every number is read in every block has nothing at rest.
  virtual void keep_memory(rt::MemoryKeeper* /*keeper*/) noexcept {}

  /// Off the audio thread, never concurrently with process(): the limiter's knee and ceiling (defaults -1
  /// and 0 dBFS). An invalid config returns invalid_argument and changes nothing.
  Status configure_limiter(const output::LimiterConfig& cfg) noexcept { return limiter_.configure(cfg); }

  // -- On the audio thread ----------------------------------------------------------------------------------

  /// How many participants the blocks from the next one on may have (Count::at_most), or have
  /// (Count::exactly): the overview's "How P is chosen". A count below 1 counts as 1, one above the
  /// executor's maximum as that maximum. The default is no ceiling. Any thread: a relaxed store, and the
  /// next process() reads it once.
  void set_participants(int count, Count rule = Count::at_most) noexcept BDSM_NONBLOCKING {
    const int c = count > 1 ? count : 1;
    now_.choice.store(rule == Count::exactly ? -c : c, std::memory_order_relaxed);
  }
  /// The same for the second group: how many participants its blocks may have, this thread among them (which
  /// takes part only where a piece is late), so 1 for none of its workers. A ceiling always; the instrument
  /// asks for fewer where it has less to do. The default is no ceiling. Any thread.
  void set_participants_ahead(int count) noexcept BDSM_NONBLOCKING {
    ahead_.choice.store(count > 1 ? count : 1, std::memory_order_relaxed);
  }

  /// Sets entry `index` of params() (exposed or reserved) to sanitize(value), taking effect at `offset` in
  /// the next process() block (a negative offset counts as 0). Before prepare() succeeds the value is stored
  /// at once. Returns false, and changes nothing, for an index outside params() or when the queue is full
  /// (counted in dropped_events()).
  bool set_param(int index, float value, int offset = 0) noexcept BDSM_NONBLOCKING;
  /// The same by stable string ID; an unknown ID returns false. A linear search: the plugin looks the
  /// indices up once, renders and state loading may use the IDs.
  bool set_param(std::string_view id, float value, int offset = 0) noexcept BDSM_NONBLOCKING;
  /// The value of entry `index` once every queued change has applied (0 for a bad index).
  [[nodiscard]] float param(int index) const noexcept BDSM_NONBLOCKING;

  /// Queues one message for the next process(). Returns false, and queues nothing, for a message that is not
  /// 1-3 bytes starting with a status byte other than SysEx (0xF0, 0xF7) with data bytes < 0x80, when the
  /// engine is not prepared, or when the queue is full (counted in dropped_events()). A negative offset
  /// counts as 0.
  bool push_midi(const std::uint8_t* bytes, int size, int offset) noexcept BDSM_NONBLOCKING;

  /// Renders n samples into out_l and out_r (overwritten; a null output is rendered and discarded; the two
  /// must not overlap), applying the queued events at their offsets, passes each output through the safety
  /// limiter (limiter()), then empties the queue. in_l and in_r are the sidechain input: both null for none,
  /// one null for a silent channel. They may alias the outputs (in-place buffers). With jobs bound, the
  /// sub-blocks run inside one block of the executor (the overview). A negative n counts as 0. Unprepared:
  /// writes silence, drops the queued MIDI and keeps the parameter values.
  void process(const float* in_l, const float* in_r, float* out_l, float* out_r,
               int n) noexcept BDSM_NONBLOCKING {
    process({.in_l = in_l, .in_r = in_r, .out_l = out_l, .out_r = out_r}, n);
  }
  /// The same with further outputs (the overview), whose buffers must overlap none of the others.
  void process(const BlockBuffers& io, int n) noexcept BDSM_NONBLOCKING;
  /// process() without a sidechain.
  void process(float* out_l, float* out_r, int n) noexcept BDSM_NONBLOCKING {
    process(nullptr, nullptr, out_l, out_r, n);
  }

  /// Silences the instrument and drops the queued MIDI; queued parameter changes apply at once, and the
  /// absolute sample count and the limiter's statistics restart. The parameter values stay, and so do
  /// set_participants()'s choice, the executor and the jobs' binding.
  void reset() noexcept BDSM_NONBLOCKING;

  // -- Reports ----------------------------------------------------------------------------------------------

  /// The absolute index of the next sample process() renders (in a hook: of the sample the event or tick
  /// precedes, or the first sample of the sub-block).
  [[nodiscard]] std::uint64_t sample_time() const noexcept { return sample_time_; }
  /// Events refused because the queue was full, since construction.
  [[nodiscard]] std::uint64_t dropped_events() const noexcept { return dropped_events_; }
  /// Events waiting for the next process().
  [[nodiscard]] int queued_events() const noexcept { return queued_; }
  /// Blocks opened on an executor since construction: unchanged by a process() that had nothing to share or
  /// was refused, so a front end knows whether the executor's report on its last block is news.
  [[nodiscard]] std::uint64_t opened_blocks() const noexcept BDSM_NONBLOCKING { return now_.opened; }
  /// Blocks the executor refused to open, since construction (the overview): each ran with one participant.
  [[nodiscard]] std::uint64_t refused_blocks() const noexcept { return now_.refused; }
  /// Both numbers for the second group's executor.
  [[nodiscard]] std::uint64_t opened_blocks_ahead() const noexcept BDSM_NONBLOCKING { return ahead_.opened; }
  /// And its refusals.
  [[nodiscard]] std::uint64_t refused_blocks_ahead() const noexcept { return ahead_.refused; }

  /// The safety limiter on every output: its knee and ceiling, and its statistics since prepare() or reset()
  /// (samples above the knee, non-finite samples, their peak).
  [[nodiscard]] const output::SafetyLimiter& limiter() const noexcept { return limiter_; }

 protected:
  /// `params` must outlive the engine (the built-in tables are static) and pass valid_table(); entries past
  /// kMaxParams are ignored.
  explicit Engine(std::span<const ParamSpec> params) noexcept;
  ~Engine() = default;  // instruments are owned by their concrete type, never deleted through Engine*

  // -- What an instrument implements ------------------------------------------------------------------------

  /// Off the audio thread: rebuild for this rate, and the jobs for executor() (null: none), which is the new
  /// one already. An instrument with jobs first lets go of the last executor: it waits until no worker is
  /// inside one, and unbinds them, so that has_jobs() is false until the next binding (rt::JobPlan::reset
  /// does both). The facade then replays every parameter through on_param(). The playing state must be
  /// silent afterwards.
  virtual Status on_prepare(double sample_rate_hz, int max_block) noexcept = 0;
  /// Silence everything now; keep the parameter values.
  virtual void on_reset() noexcept BDSM_NONBLOCKING = 0;
  /// A queued message, at its sample.
  virtual void on_midi(const MidiMessage& m) noexcept BDSM_NONBLOCKING = 0;
  /// A parameter's new (sanitized) value: at its sample, or replayed by prepare().
  virtual void on_param(int index, float value) noexcept BDSM_NONBLOCKING = 0;
  /// A control tick, before the sample whose absolute index is a multiple of kControlPeriod.
  virtual void on_control_tick() noexcept BDSM_NONBLOCKING {}
  /// Render n (1 to kControlPeriod) samples, overwriting out_l and out_r (never null). in_l and in_r are the
  /// sidechain (copies that never alias the outputs) or both null.
  virtual void render(const float* in_l, const float* in_r, float* out_l, float* out_r,
                      int n) noexcept BDSM_NONBLOCKING = 0;
  /// The instrument has jobs bound to executor(): its blocks are opened there. The default: it has none, and
  /// the executor is never touched.
  [[nodiscard]] virtual bool has_jobs() const noexcept BDSM_NONBLOCKING { return false; }
  /// The participants this block needs, of at most `cap`, by the work predicted from what sounds as it
  /// starts, before its events (threads on demand; the overview). Asked once per block, only of an instrument
  /// with jobs and never under Count::exactly; a value outside 1 .. cap is clamped. The default: all of them.
  [[nodiscard]] virtual int on_block_participants(int cap) noexcept BDSM_NONBLOCKING { return cap; }
  /// The instrument has work bound to ahead(): its blocks are opened there too. The default: it has none.
  [[nodiscard]] virtual bool has_work_ahead() const noexcept BDSM_NONBLOCKING { return false; }
  /// The participants that work needs in this block, of at most `cap`, by what sounds as it starts; 1 wakes
  /// nobody. Asked once per block, of an instrument with work ahead only. The default: all of them.
  [[nodiscard]] virtual int on_block_participants_ahead(int cap) noexcept BDSM_NONBLOCKING { return cap; }

  // -- What an instrument may ask ---------------------------------------------------------------------------

  /// prepare()'s executor; null: none.
  [[nodiscard]] rt::Executor* executor() const noexcept BDSM_NONBLOCKING { return now_.executor; }
  /// In render(): the participants of this block, the most a job in it may ask for.
  [[nodiscard]] int block_participants() const noexcept BDSM_NONBLOCKING { return now_.participants; }
  /// prepare()'s second executor; null: none.
  [[nodiscard]] rt::Executor* ahead() const noexcept BDSM_NONBLOCKING { return ahead_.executor; }
  /// In render(): the participants of this block on it.
  [[nodiscard]] int block_participants_ahead() const noexcept BDSM_NONBLOCKING { return ahead_.participants; }
  /// In render(): for how many samples from the sub-block's first one on nothing but messages comes in this
  /// block (the overview, "Looking ahead"); `most` at the most, and at least 1.
  [[nodiscard]] int only_messages_for(int most) const noexcept BDSM_NONBLOCKING;
  /// In render(): f(message, offset) for each message that comes within the next `samples` of these, in their
  /// order. The offset counts from the sub-block's first sample: 1 to samples - 1, for those that came before
  /// it are out. (The message's own is still the one in the block.)
  template <class F>
  void messages_within(int samples, const F& f) const noexcept BDSM_NONBLOCKING {
    for (int e = walk_.event; e < queued_; ++e) {
      const Event& ev = queue_[static_cast<std::size_t>(e)];
      const std::int64_t offset = std::int64_t{ev.offset} - walk_.at;
      if (offset >= samples) return;
      if (ev.param < 0) f(MidiMessage{ev.offset, ev.size, ev.bytes}, static_cast<int>(offset));
    }
  }
  /// In render(): where the sub-block's samples of further output `j`, 0 to kMostFurther - 1, go, on side 0,
  /// the left one, or 1; they are 0 so far. Null: nobody wants them.
  [[nodiscard]] float* further(int j, int side) const noexcept BDSM_NONBLOCKING {
    return further_[static_cast<std::size_t>(j)][static_cast<std::size_t>(side)];
  }

 private:
  /// A queued event: a MIDI message (param < 0) or a parameter change.
  struct Event {
    std::uint32_t offset = 0;             ///< its sample in the block
    std::int16_t param = -1;              ///< the entry it changes; -1: a MIDI message
    std::uint8_t size = 0;                ///< a message's length in bytes, 1-3
    std::array<std::uint8_t, 3> bytes{};  ///< its bytes
    float value = 0.0F;                   ///< a change's sanitized value
  };

  /// How far process() has come in its block, for an instrument that looks ahead.
  struct Walk {
    int event = 0;  ///< the first event in the queue that is still to come
    int at = 0;     ///< the sub-block's first sample
    int end = 0;    ///< how many samples the block has
  };

  /// A group of threads, and the blocks that the facade opens on it.
  struct Group {
    rt::Executor* executor = nullptr;  ///< whose threads they are; null: none
    std::uint64_t opened = 0;          ///< blocks opened there: the next one's id, never reused
    std::uint64_t refused = 0;         ///< and refused
    int participants = 1;              ///< the present block's
    bool open = false;                 ///< the present block is open there
    /// The front end's choice in one word, so that the audio thread never reads half of it: the count,
    /// negative for Count::exactly.
    std::atomic<int> choice{std::numeric_limits<int>::max()};
  };

  /// Queues `ev` in order of offset; false, and counted, if the queue is full.
  bool enqueue(const Event& ev) noexcept BDSM_NONBLOCKING;
  /// Hands `ev` to the instrument's hook.
  void dispatch(const Event& ev) noexcept BDSM_NONBLOCKING;
  /// Chooses the block's participants in both groups and opens it there (the overview's table), where there
  /// is something to share.
  void open_blocks(int n) noexcept BDSM_NONBLOCKING;
  /// A block of `participants` on g's executor; one participant if it refuses, which is counted.
  static void open(Group& g, int participants) noexcept BDSM_NONBLOCKING;
  /// Closes the present block on g, if one is open there.
  static void close(Group& g) noexcept BDSM_NONBLOCKING;

  std::span<const ParamSpec> params_;              ///< the instrument's table
  std::array<float, kMaxParams> values_{};         ///< each entry's value after every queued change
  std::array<Event, kMaxEventsPerBlock> queue_{};  ///< the next block's events, by offset, then push order
  int queued_ = 0;                                 ///< how many
  Walk walk_;                                      ///< where the present render() is among them
  std::array<float, kControlPeriod> side_l_{};     ///< the sub-block's sidechain, left (a copy)
  std::array<float, kControlPeriod> side_r_{};     ///< right
  std::array<float, kControlPeriod> discard_l_{};  ///< where a null left output goes
  std::array<float, kControlPeriod> discard_r_{};  ///< and a null right one
  std::array<std::array<float*, 2>, kMostFurther> further_{};  ///< further()'s, at the present sub-block
  output::SafetyLimiter limiter_;                              ///< the output stage of every channel
  double sample_rate_hz_ = 0.0;                                ///< sample_rate_hz()
  int max_block_ = 0;                                          ///< max_block()
  bool prepared_ = false;                                      ///< prepared()
  std::uint64_t sample_time_ = 0;                              ///< sample_time()
  std::uint64_t dropped_events_ = 0;                           ///< dropped_events()
  Group now_;    ///< the threads that share the samples due now: executor()
  Group ahead_;  ///< and those that work ahead of them: ahead()
};

}  // namespace bdsm::engine
