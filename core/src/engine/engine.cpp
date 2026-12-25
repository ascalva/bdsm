// -- Engine / Engine: the queue, the sub-blocks and the block's threads -------------------------------------
// OBJECT:    engine.hpp's functions: prepare() and reset(); the event queue (set_param, push_midi, enqueue,
//            dispatch); and process(), which walks a block sub-block by sub-block inside the executor's
//            block (open_block).
// INVARIANT: engine.hpp's: the output depends on absolute sample positions alone, never on the blocks or the
//            participants; a block opened on the executor is closed in the same process(); nothing the audio
//            thread calls allocates or blocks.
// ENFORCED:  test: as engine.hpp says (test_engine.cpp, test_engine_jobs.cpp, test_realtime.cpp; the mutant
//            W14 removes process()'s end_block).
// SEE:       engine.hpp (the interface, the timing rules and the threads, explained there).
//
// process() in order: the block's threads; then, until the last sample, the events due, a control tick if the
// sample's index is a multiple of the period, and render() up to the next event, the next tick or the block's
// end; the events past the end; the executor's block closed; the limiter over the whole block. The queue is
// kept sorted by offset as events come in (enqueue), so the walk takes them from its front.

#include "bdsm/engine/engine.hpp"

#include <algorithm>
#include <cmath>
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

/// An event's offset as the queue keeps it: a negative one counts as 0.
std::uint32_t clamp_offset(int offset) noexcept BDSM_NONBLOCKING {
  return offset > 0 ? static_cast<std::uint32_t>(offset) : 0U;
}

}  // namespace

// ===========================================================================================================
// Off the audio thread
// ===========================================================================================================

Engine::Engine(std::span<const ParamSpec> params) noexcept
    : params_(params.first(std::min<std::size_t>(params.size(), kMaxParams))) {
  for (std::size_t i = 0; i < params_.size(); ++i) values_[i] = params_[i].def;
}

Status Engine::prepare(double sample_rate_hz, int max_block, rt::Executor* executor) noexcept {
  prepared_ = false;
  queued_ = 0;  // values_ already holds the queued parameter changes; the MIDI goes
  sample_time_ = 0;
  limiter_.reset_stats();
  if (!std::isfinite(sample_rate_hz) || sample_rate_hz <= 0.0 || sample_rate_hz > kMaxSampleRateHz ||
      max_block < 0) {
    return Status::invalid_argument;
  }
  sample_rate_hz_ = sample_rate_hz;
  max_block_ = max_block;
  // Before on_prepare, which sizes the instrument's jobs for it. A refusal above leaves the last one: the
  // instrument's jobs may still be bound to it.
  executor_ = executor;
  const Status s = on_prepare(sample_rate_hz, max_block);
  if (s != Status::ok) return s;
  for (std::size_t i = 0; i < params_.size(); ++i) on_param(static_cast<int>(i), values_[i]);
  prepared_ = true;
  return Status::ok;
}

// ===========================================================================================================
// Events
// ===========================================================================================================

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

bool Engine::set_param(std::string_view id, float value, int offset) noexcept BDSM_NONBLOCKING {
  return set_param(engine::find_param(params_, id), value, offset);
}

float Engine::param(int index) const noexcept BDSM_NONBLOCKING {
  if (index < 0 || static_cast<std::size_t>(index) >= params_.size()) return 0.0F;
  return values_[static_cast<std::size_t>(index)];
}

bool Engine::push_midi(const std::uint8_t* bytes, int size, int offset) noexcept BDSM_NONBLOCKING {
  if (!prepared_ || !well_formed(bytes, size)) return false;
  Event ev;
  ev.offset = clamp_offset(offset);
  ev.size = static_cast<std::uint8_t>(size);
  for (int i = 0; i < size; ++i) ev.bytes[static_cast<std::size_t>(i)] = bytes[i];
  return enqueue(ev);
}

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

bool Engine::open_block(int n) noexcept BDSM_NONBLOCKING {
  block_participants_ = 1;
  if (executor_ == nullptr || n <= 0 || !has_jobs()) return false;   // nothing to share: wake nobody
  const int choice = participants_.load(std::memory_order_relaxed);  // negative: Count::exactly
  const int cap = std::clamp(choice < 0 ? -choice : choice, 1, executor_->max_participants());
  const int p = choice < 0 ? cap : std::clamp(on_block_participants(cap), 1, cap);
  if (executor_->begin_block(block_id_, p) != Status::ok) {
    ++refused_blocks_;  // its last block is still open: one participant, whose jobs run in that one
    return false;
  }
  ++block_id_;
  block_participants_ = p;
  return true;
}

void Engine::process(const float* in_l, const float* in_r, float* out_l, float* out_r,
                     int n) noexcept BDSM_NONBLOCKING {
  if (n < 0) n = 0;
  if (!prepared_) {
    if (out_l != nullptr) std::fill(out_l, out_l + n, 0.0F);
    if (out_r != nullptr) std::fill(out_r, out_r + n, 0.0F);
    queued_ = 0;
    return;
  }
  const bool open = open_block(n);  // before the block's events: the prediction is of what sounds already
  const bool side = in_l != nullptr || in_r != nullptr;
  if (side && in_l == nullptr) side_l_.fill(0.0F);  // a missing sidechain channel reads as silence
  if (side && in_r == nullptr) side_r_.fill(0.0F);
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
    const float* sl = nullptr;
    const float* sr = nullptr;
    if (side) {
      // Copy first: the instrument may write the outputs before it reads the input.
      if (in_l != nullptr) std::copy(in_l + pos, in_l + end, side_l_.begin());
      if (in_r != nullptr) std::copy(in_r + pos, in_r + end, side_r_.begin());
      sl = side_l_.data();
      sr = side_r_.data();
    }
    render(sl, sr, out_l != nullptr ? out_l + pos : discard_l_.data(),
           out_r != nullptr ? out_r + pos : discard_r_.data(), len);
    sample_time_ += static_cast<std::uint64_t>(len);
    pos = end;
  }
  if (open) executor_->end_block();  // before the output stage, which shares nothing: the workers may go
  // The output stage, once the whole block is rendered (every sidechain sample has been read,
  // so in-place buffers are safe). The limiter is memoryless: splitting the block changes nothing.
  limiter_.process(out_l, n);
  limiter_.process(out_r, n);
  queued_ = 0;
}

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
