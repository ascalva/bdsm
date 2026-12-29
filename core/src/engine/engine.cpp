// -- Engine / Engine: the queue, the sub-blocks and the block's threads -------------------------------------
// OBJECT:    engine.hpp's functions: prepare() and reset(); the event queue (set_param, push_midi, enqueue,
//            dispatch); and process(), which walks a block sub-block by sub-block inside the executors'
//            blocks (open_blocks).
// INVARIANT: engine.hpp's: the output depends on absolute sample positions alone, never on the blocks or the
//            participants; a block opened on an executor is closed in the same process(); nothing the audio
//            thread calls allocates or blocks.
// ENFORCED:  test: as engine.hpp says (test_engine.cpp, test_engine_jobs.cpp, test_realtime.cpp; the mutant
//            W14 removes process()'s end_block).
// SEE:       engine.hpp (the interface, the timing rules and the threads, explained there).
//
// process() in order: the block's threads; then, until the last sample, the events due, a control tick if the
// sample's index is a multiple of the period, and render() up to the next event, the next tick or the block's
// end; the events past the end; the executors' blocks closed; the limiter over the whole block, on every
// output. The queue is kept sorted by offset as events come in (enqueue), so the walk takes them from its
// front.

#include "bdsm/engine/engine.hpp"

#include <algorithm>
#include <utility>

namespace bdsm::engine {

namespace {

/// True for a 1-3 byte message the facade queues: a status byte other than SysEx start and
/// end, then data bytes. Length checks per status belong to the decoder (control layer).
bool well_formed(const std::uint8_t* bytes, int size) noexcept BDSM_NONBLOCKING {
  if (bytes == nullptr || size < 1 || size > 3) return false;
  const std::uint8_t status = bytes[0];
  if ((status & 0x80U) == 0 || status == 0xF0U || status == 0xF7U) return false;
  for (int i = 1; i < size; ++i) {
    if ((bytes[i] & 0x80U) != 0) return false;
  }
  return true;
}

/// Silence in n samples of x, if there is an x.
void clear(float* x, int n) noexcept BDSM_NONBLOCKING {
  if (x != nullptr) std::fill(x, x + n, 0.0F);
}

/// An event's offset as the queue keeps it: a negative one counts as 0.
std::uint32_t clamp_offset(int offset) noexcept BDSM_NONBLOCKING {
  return offset > 0 ? static_cast<std::uint32_t>(offset) : 0U;
}

}  // namespace

// ===========================================================================================================
// Off the audio thread
// ===========================================================================================================

/// Every value at its default. Entries past kMaxParams are left out.
Engine::Engine(std::span<const ParamSpec> params) noexcept
    : params_(params.first(std::min<std::size_t>(params.size(), kMaxParams))) {
  for (std::size_t i = 0; i < params_.size(); ++i) values_[i] = params_[i].def;
}

/// The arguments, then the instrument, then every parameter's value to it; prepared only if all went well.
Status Engine::prepare(double sample_rate_hz, int max_block, rt::Executor* executor,
                       rt::Executor* ahead) noexcept {
  prepared_ = false;
  queued_ = 0;  // values_ already holds the queued parameter changes; the MIDI goes
  sample_time_ = 0;
  limiter_.reset_stats();
  // The instrument does not hear of what is refused here, and keeps all it has. So a front end must not take
  // away what it gave the instrument to read (EngineProcessor::prepareToPlay asks takes_rate() first).
  if (!takes_rate(sample_rate_hz) || max_block < 0 || (ahead != nullptr && ahead == executor)) {
    return Status::invalid_argument;
  }
  sample_rate_hz_ = sample_rate_hz;
  max_block_ = max_block;
  // Before on_prepare, which sizes the instrument's jobs for them. A refusal above leaves the last ones: the
  // instrument's jobs may still be bound to them.
  now_.executor = executor;
  ahead_.executor = ahead;
  const Status s = on_prepare(sample_rate_hz, max_block);
  if (s != Status::ok) return s;
  for (std::size_t i = 0; i < params_.size(); ++i) on_param(static_cast<int>(i), values_[i]);
  prepared_ = true;
  return Status::ok;
}

// ===========================================================================================================
// Events
// ===========================================================================================================

/// The value as the table allows it: an event for the next block, or only kept if there is no block yet.
bool Engine::set_param(int index, float value, int offset) noexcept BDSM_NONBLOCKING {
  if (index < 0 || static_cast<std::size_t>(index) >= params_.size()) return false;
  const auto i = static_cast<std::size_t>(index);
  const float v = sanitize(params_[i], value);
  if (!prepared_) {  // prepare() hands every value to the instrument
    values_[i] = v;
    return true;
  }
  Event ev;
  ev.offset = clamp_offset(offset);
  ev.param = static_cast<std::int16_t>(index);
  ev.value = v;
  return enqueue(ev);
}

/// By the ID's place in the table; -1, which the other one refuses, for an ID that is not there.
bool Engine::set_param(std::string_view id, float value, int offset) noexcept BDSM_NONBLOCKING {
  return set_param(engine::find_param(params_, id), value, offset);
}

/// Out of values_, which enqueue() keeps ahead of the queue.
float Engine::param(int index) const noexcept BDSM_NONBLOCKING {
  if (index < 0 || static_cast<std::size_t>(index) >= params_.size()) return 0.0F;
  return values_[static_cast<std::size_t>(index)];
}

/// The message's bytes as they came: their meaning is the instrument's.
bool Engine::push_midi(const std::uint8_t* bytes, int size, int offset) noexcept BDSM_NONBLOCKING {
  if (!prepared_ || !well_formed(bytes, size)) return false;
  Event ev;
  ev.offset = clamp_offset(offset);
  ev.size = static_cast<std::uint8_t>(size);
  for (int i = 0; i < size; ++i) ev.bytes[static_cast<std::size_t>(i)] = bytes[i];
  return enqueue(ev);
}

/// Behind every event that is due no later. A change's value goes into values_ at once, unless a change of
/// the same entry is queued for later.
bool Engine::enqueue(const Event& ev) noexcept BDSM_NONBLOCKING {
  if (queued_ >= kMaxEventsPerBlock) {
    ++dropped_events_;
    return false;
  }
  // Insert after every event with an offset <= this one: a stable sort by offset. In-order
  // pushes (as a host's MIDI buffer delivers them) append without moving anything.
  int pos = queued_;
  while (pos > 0 && queue_[static_cast<std::size_t>(pos - 1)].offset > ev.offset) {
    queue_[static_cast<std::size_t>(pos)] = queue_[static_cast<std::size_t>(pos - 1)];
    --pos;
  }
  queue_[static_cast<std::size_t>(pos)] = ev;
  ++queued_;
  if (ev.param >= 0) {
    // values_ holds the value once the queue has run: this change's, unless a later queued
    // change to the same entry overrides it.
    bool last = true;
    for (int e = pos + 1; e < queued_ && last; ++e)
      last = queue_[static_cast<std::size_t>(e)].param != ev.param;
    if (last) values_[static_cast<std::size_t>(ev.param)] = ev.value;
  }
  return true;
}

/// A change to on_param(), a message to on_midi().
void Engine::dispatch(const Event& ev) noexcept BDSM_NONBLOCKING {
  if (ev.param >= 0) {
    on_param(ev.param, ev.value);
    return;
  }
  MidiMessage m;
  m.offset = ev.offset;
  m.size = ev.size;
  m.bytes = ev.bytes;
  on_midi(m);
}

// ===========================================================================================================
// A block
// ===========================================================================================================

/// The ids count what was opened, so a refused block uses none up.
void Engine::open(Group& g, int participants) noexcept BDSM_NONBLOCKING {
  g.open = g.executor->begin_block(g.opened, participants) == Status::ok;
  if (g.open) {
    ++g.opened;
    g.participants = participants;
  } else {
    ++g.refused;  // its last block is still open: one participant, whose jobs run in that one
  }
}

/// The queue goes by the offsets, and an event past the block's end is due after its last sample.
int Engine::only_messages_for(int most) const noexcept BDSM_NONBLOCKING {
  const int way = std::min(most, walk_.end - walk_.at);
  for (int e = walk_.event; e < queued_; ++e) {
    const Event& ev = queue_[static_cast<std::size_t>(e)];
    const std::int64_t offset = std::int64_t{ev.offset} - walk_.at;
    if (offset >= way) break;
    if (ev.param >= 0) return static_cast<int>(offset);
  }
  return way;
}

/// Never a block that somebody else left open: g.open is false for it.
void Engine::close(Group& g) noexcept BDSM_NONBLOCKING {
  if (g.open) g.executor->end_block();
  g.open = false;
}

/// The first group's block comes first: its threads are waited for soonest, so they are to be woken first
/// (engine.hpp's overview, "The second group of threads").
void Engine::open_blocks(int n) noexcept BDSM_NONBLOCKING {
  now_.participants = ahead_.participants = 1;
  if (n <= 0) return;  // nothing to share: wake nobody
  if (now_.executor != nullptr && has_jobs()) {
    const int choice = now_.choice.load(std::memory_order_relaxed);  // negative: Count::exactly
    const int cap = std::clamp(choice < 0 ? -choice : choice, 1, now_.executor->max_participants());
    open(now_, choice < 0 ? cap : std::clamp(on_block_participants(cap), 1, cap));
  }
  if (ahead_.executor != nullptr && has_work_ahead()) {
    const int cap =
        std::clamp(ahead_.choice.load(std::memory_order_relaxed), 1, ahead_.executor->max_participants());
    open(ahead_, std::clamp(on_block_participants_ahead(cap), 1, cap));
  }
}

/// The walk of this file's overview.
void Engine::process(const BlockBuffers& io, int n) noexcept BDSM_NONBLOCKING {
  if (n < 0) n = 0;
  for (const auto& pair : io.further) clear(pair[0], n), clear(pair[1], n);
  if (!prepared_) {
    clear(io.out_l, n), clear(io.out_r, n);
    queued_ = 0;
    return;
  }
  open_blocks(n);  // before the block's events: the prediction is of what sounds already
  const bool side = io.in_l != nullptr || io.in_r != nullptr;
  if (side && io.in_l == nullptr) side_l_.fill(0.0F);  // a missing sidechain channel reads as silence
  if (side && io.in_r == nullptr) side_r_.fill(0.0F);
  const auto period = static_cast<std::uint64_t>(kControlPeriod);
  int e = 0;  // next queued event
  int pos = 0;
  for (;;) {
    // At the end of the block every remaining event is due: offsets >= n land between this
    // block's last sample and the next block's first.
    const bool at_end = pos >= n;
    while (e < queued_ && (at_end || std::cmp_less_equal(queue_[static_cast<std::size_t>(e)].offset, pos))) {
      dispatch(queue_[static_cast<std::size_t>(e)]);
      ++e;
    }
    if (at_end) break;
    const std::uint64_t phase = sample_time_ % period;
    if (phase == 0) on_control_tick();
    // The sub-block ends at the next event, the next tick or the end of the block.
    int end = n;
    if (e < queued_) end = std::min<int>(end, static_cast<int>(queue_[static_cast<std::size_t>(e)].offset));
    end = std::min<int>(end, pos + static_cast<int>(period - phase));
    const int len = end - pos;  // 1 to kControlPeriod: every event at or before pos is out
    const BlockBuffers here = io.from(pos);
    const float* sl = nullptr;
    const float* sr = nullptr;
    if (side) {
      // Copy first: the instrument may write the outputs before it reads the input.
      if (here.in_l != nullptr) std::copy(here.in_l, here.in_l + len, side_l_.begin());
      if (here.in_r != nullptr) std::copy(here.in_r, here.in_r + len, side_r_.begin());
      sl = side_l_.data();
      sr = side_r_.data();
    }
    further_ = here.further;
    walk_ = {.event = e, .at = pos, .end = n};
    render(sl, sr, here.out_l != nullptr ? here.out_l : discard_l_.data(),
           here.out_r != nullptr ? here.out_r : discard_r_.data(), len);
    sample_time_ += static_cast<std::uint64_t>(len);
    pos = end;
  }
  close(now_);  // before the output stage, which shares nothing: the workers may go
  close(ahead_);
  // The output stage, once the whole block is rendered (every sidechain sample has been read,
  // so in-place buffers are safe). The limiter is memoryless: splitting the block changes nothing.
  limiter_.process(io.out_l, n);
  limiter_.process(io.out_r, n);
  for (const auto& pair : io.further) limiter_.process(pair[0], n), limiter_.process(pair[1], n);
  queued_ = 0;
}

/// Queued changes of parameters are applied now, since their block will not come; queued messages go.
void Engine::reset() noexcept BDSM_NONBLOCKING {
  sample_time_ = 0;
  limiter_.reset_stats();
  if (prepared_) {
    on_reset();
    // Queued parameter changes apply now, in time order; values_ already holds the result.
    for (int e = 0; e < queued_; ++e) {
      const Event& ev = queue_[static_cast<std::size_t>(e)];
      if (ev.param >= 0) on_param(ev.param, ev.value);
    }
  }
  queued_ = 0;
}

}  // namespace bdsm::engine
