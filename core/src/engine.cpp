#include "pm/engine/engine.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace pm::engine {

namespace {

/// True for a 1-3 byte message the facade queues: a status byte other than SysEx start and
/// end, then data bytes. Length checks per status belong to the decoder (control layer).
bool well_formed(const std::uint8_t* bytes, int size) noexcept PM_NONBLOCKING {
  if (bytes == nullptr || size < 1 || size > 3) return false;
  const std::uint8_t status = bytes[0];
  if ((status & 0x80U) == 0 || status == 0xF0U || status == 0xF7U) return false;
  for (int i = 1; i < size; ++i) {
    if ((bytes[i] & 0x80U) != 0) return false;
  }
  return true;
}

std::uint32_t clamp_offset(int offset) noexcept PM_NONBLOCKING {
  return offset > 0 ? static_cast<std::uint32_t>(offset) : 0U;
}

}  // namespace

Engine::Engine(std::span<const ParamSpec> params) noexcept
    : params_(params.first(std::min<std::size_t>(params.size(), kMaxParams))) {
  for (std::size_t i = 0; i < params_.size(); ++i) values_[i] = params_[i].def;
}

Status Engine::prepare(double sample_rate_hz, int max_block) noexcept {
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
  const Status s = on_prepare(sample_rate_hz, max_block);
  if (s != Status::ok) return s;
  for (std::size_t i = 0; i < params_.size(); ++i) on_param(static_cast<int>(i), values_[i]);
  prepared_ = true;
  return Status::ok;
}

bool Engine::set_param(int index, float value, int offset) noexcept PM_NONBLOCKING {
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

bool Engine::set_param(std::string_view id, float value, int offset) noexcept PM_NONBLOCKING {
  return set_param(engine::find_param(params_, id), value, offset);
}

float Engine::param(int index) const noexcept {
  if (index < 0 || static_cast<std::size_t>(index) >= params_.size()) return 0.0F;
  return values_[static_cast<std::size_t>(index)];
}

bool Engine::push_midi(const std::uint8_t* bytes, int size, int offset) noexcept PM_NONBLOCKING {
  if (!prepared_ || !well_formed(bytes, size)) return false;
  Event ev;
  ev.offset = clamp_offset(offset);
  ev.size = static_cast<std::uint8_t>(size);
  for (int i = 0; i < size; ++i) ev.bytes[static_cast<std::size_t>(i)] = bytes[i];
  return enqueue(ev);
}

bool Engine::enqueue(const Event& ev) noexcept PM_NONBLOCKING {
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

void Engine::dispatch(const Event& ev) noexcept PM_NONBLOCKING {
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

void Engine::process(const float* in_l, const float* in_r, float* out_l, float* out_r,
                     int n) noexcept PM_NONBLOCKING {
  if (n < 0) n = 0;
  if (!prepared_) {
    if (out_l != nullptr) std::fill(out_l, out_l + n, 0.0F);
    if (out_r != nullptr) std::fill(out_r, out_r + n, 0.0F);
    queued_ = 0;
    return;
  }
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
  // The output stage, once the whole block is rendered (every sidechain sample has been read,
  // so in-place buffers are safe). The limiter is memoryless: splitting the block changes nothing.
  limiter_.process(out_l, n);
  limiter_.process(out_r, n);
  queued_ = 0;
}

void Engine::reset() noexcept PM_NONBLOCKING {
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

}  // namespace pm::engine
