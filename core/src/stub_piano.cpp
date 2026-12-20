#include "pm/engine/stub_piano.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <numbers>

#include "pm/fp.hpp"

namespace pm::engine {

namespace {

constexpr std::uint8_t kSustainCc = 64;
constexpr std::uint8_t kAllSoundOffCc = 120;
constexpr std::uint8_t kResetControllersCc = 121;
constexpr std::uint8_t kAllNotesOffCc = 123;
constexpr double kSnap = 1e-12;  ///< smoothers jump to their target from this close (no denormals)

std::size_t key_index(int note) noexcept { return static_cast<std::size_t>(note - StubPiano::kLowestKey); }

}  // namespace

int StubPiano::sounding_keys() const noexcept {
  return static_cast<int>(std::count_if(keys_.begin(), keys_.end(), [](const Key& k) { return k.sounding; }));
}

Status StubPiano::on_prepare(double sample_rate_hz, int /*max_block*/) noexcept {
  for (int i = 0; i < kKeys; ++i) {
    const auto k = static_cast<std::size_t>(i);
    const double f_hz = 440.0 * std::exp2(static_cast<double>(kLowestKey + i - 69) / 12.0);
    const double w = 2.0 * std::numbers::pi * f_hz / sample_rate_hz;
    audible_[k] = f_hz < 0.45 * sample_rate_hz;
    rot_c_[k] = std::cos(w);
    rot_s_[k] = std::sin(w);
  }
  attack_samples_ = std::max(1.0, kAttackS * sample_rate_hz);
  release_samples_ = std::max(1.0, kReleaseS * sample_rate_hz);
  smooth_ = 1.0 - std::exp(-1.0 / (kSmoothingS * sample_rate_hz));
  on_reset();
  return Status::ok;
}

void StubPiano::on_reset() noexcept PM_NONBLOCKING {
  keys_.fill(Key{});
  sustain_ = false;
  gain_ = gain_target_;
  monitor_ = monitor_target_;
  fresh_ = true;
}

void StubPiano::on_param(int index, float value) noexcept PM_NONBLOCKING {
  switch (index) {
    case piano::param::output_gain_db:
      gain_target_ = std::pow(10.0, static_cast<double>(value) / 20.0);
      break;
    case piano::param::sidechain_monitor:
      monitor_target_ = value >= 0.5F ? 1.0 : 0.0;
      break;
    default:
      return;  // stored by the facade only
  }
  if (fresh_) {  // nothing rendered since prepare or reset: no ramp from the old value
    gain_ = gain_target_;
    monitor_ = monitor_target_;
  }
}

void StubPiano::on_midi(const MidiMessage& m) noexcept PM_NONBLOCKING {
  const std::uint8_t status = m.bytes[0];
  if (status >= 0xF0U || m.size != 3) return;  // system messages; program change, aftertouch
  const unsigned type = status & 0xF0U;
  const std::uint8_t d1 = m.bytes[1];
  const std::uint8_t d2 = m.bytes[2];
  if (type == 0x90U && d2 > 0) {
    note_on(d1, d2);
  } else if (type == 0x80U || type == 0x90U) {
    note_off(d1);
  } else if (type == 0xB0U) {
    switch (d1) {
      case kSustainCc:
        sustain_ = d2 >= 64;
        if (!sustain_) release_unheld();
        break;
      case kResetControllersCc:
        sustain_ = false;
        release_unheld();
        break;
      case kAllNotesOffCc:
        for (int note = kLowestKey; note <= kHighestKey; ++note) note_off(note);
        break;
      case kAllSoundOffCc:
        for (Key& k : keys_) k = Key{};
        break;
      default:
        break;
    }
  }
}

void StubPiano::note_on(int note, int velocity) noexcept PM_NONBLOCKING {
  if (note < kLowestKey || note > kHighestKey || !audible_[key_index(note)]) return;
  Key& k = keys_[key_index(note)];
  if (!k.sounding) {
    k = Key{};
    k.sounding = true;
  }
  k.held = true;
  k.sustained = false;
  k.target = kPeakLevel * static_cast<double>(velocity) / 127.0;
  k.step = (k.target - k.env) / attack_samples_;
}

void StubPiano::note_off(int note) noexcept PM_NONBLOCKING {
  if (note < kLowestKey || note > kHighestKey) return;
  Key& k = keys_[key_index(note)];
  k.held = false;
  if (!k.sounding) return;
  if (sustain_) {
    k.sustained = true;
  } else {
    release(k);
  }
}

void StubPiano::release(Key& k) const noexcept PM_NONBLOCKING {
  k.sustained = false;
  k.target = 0.0;
  k.step = -k.env / release_samples_;
}

void StubPiano::release_unheld() noexcept PM_NONBLOCKING {
  for (Key& k : keys_) {
    if (k.sounding && !k.held && k.sustained) release(k);
  }
}

void StubPiano::render(const float* in_l, const float* in_r, float* out_l, float* out_r,
                       int n) noexcept PM_NONBLOCKING {
  fresh_ = false;
  std::array<double, kControlPeriod> sum{};
  const auto len = static_cast<std::size_t>(n);
  for (std::size_t k = 0; k < keys_.size(); ++k) {
    Key& key = keys_[k];
    if (!key.sounding) continue;
    const double rc = rot_c_[k];
    const double rs = rot_s_[k];
    double c = key.c;
    double s = key.s;
    double env = key.env;
    for (std::size_t i = 0; i < len; ++i) {
      if (key.step != 0.0) {
        env += key.step;
        if ((key.step > 0.0 && env >= key.target) || (key.step < 0.0 && env <= key.target)) {
          env = key.target;
          key.step = 0.0;
        }
      }
      sum[i] = fmadd(env, s, sum[i]);
      const double c2 = fmadd(c, rc, -(s * rs));
      const double s2 = fmadd(s, rc, c * rs);
      const double g = fmadd(-0.5, fmadd(c2, c2, s2 * s2), 1.5);  // keeps |phasor| at 1
      c = c2 * g;
      s = s2 * g;
    }
    key.c = c;
    key.s = s;
    key.env = env;
    if (key.step == 0.0 && env <= 0.0) key = Key{};  // released to silence
  }
  const bool side = in_l != nullptr && in_r != nullptr;
  for (std::size_t i = 0; i < len; ++i) {
    gain_ = fmadd(gain_target_ - gain_, smooth_, gain_);
    if (std::fabs(gain_target_ - gain_) < kSnap) gain_ = gain_target_;
    monitor_ = fmadd(monitor_target_ - monitor_, smooth_, monitor_);
    if (std::fabs(monitor_target_ - monitor_) < kSnap) monitor_ = monitor_target_;
    double l = sum[i];
    double r = sum[i];
    if (side) {
      l = fmadd(monitor_, static_cast<double>(in_l[i]), l);
      r = fmadd(monitor_, static_cast<double>(in_r[i]), r);
    }
    out_l[i] = static_cast<float>(gain_ * l);
    out_r[i] = static_cast<float>(gain_ * r);
  }
}

}  // namespace pm::engine
