// -- Engine / StubPiano: the keys, their serial render and their job ----------------------------------------
// OBJECT:    stub_piano.hpp's functions: what a MIDI message and a parameter do to the keys; render(), the
//            keys' sum, as the job or serially (play_keys), and the output stage after it; and the job: its
//            units built at prepare() (build_job), played by any participant (play_run) and folded into the
//            sum on the audio thread (mix_run).
// INVARIANT: play_run() and mix_run() together do play_keys()'s arithmetic, operation by operation, on the
//            same operands, so the sum has the same bits; a unit touches its own keys and rows only.
// ENFORCED:  test: as stub_piano.hpp says (test_engine.cpp, test_engine_jobs.cpp; the mutant W13 folds the
//            units in the order they finished).
// SEE:       stub_piano.hpp (the model, and why the job has the serial render's bits); rt/job.hpp.
//
// The recurrence stands twice, in play_keys() and in play_run(), on purpose: the first is the reference that
// the tests hold the job against, and a change to one alone fails them.

#include "bdsm/engine/stub_piano.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <numbers>

#include "bdsm/fp.hpp"

namespace bdsm::engine {

namespace {

constexpr std::uint8_t kSustainCc = 64;
constexpr std::uint8_t kAllSoundOffCc = 120;
constexpr std::uint8_t kResetControllersCc = 121;
constexpr std::uint8_t kAllNotesOffCc = 123;
constexpr double kSnap = 1e-12;  ///< smoothers jump to their target from this close (no denormals)

/// A MIDI note's place in keys_.
std::size_t key_index(int note) noexcept { return static_cast<std::size_t>(note - StubPiano::kLowestKey); }

}  // namespace

// ===========================================================================================================
// Prepare, reset, parameters
// ===========================================================================================================

Status StubPiano::on_prepare(double sample_rate_hz, int /*max_block*/) noexcept {
  const Status job = build_job();  // first, so that the job lets go of the last prepare()'s executor
  if (job != Status::ok) return job;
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

void StubPiano::on_reset() noexcept BDSM_NONBLOCKING {
  keys_.fill(Key{});
  sustain_ = false;
  gain_ = gain_target_;
  monitor_ = monitor_target_;
  fresh_ = true;
}

void StubPiano::on_param(int index, float value) noexcept BDSM_NONBLOCKING {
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

// ===========================================================================================================
// MIDI
// ===========================================================================================================

void StubPiano::on_midi(const MidiMessage& m) noexcept BDSM_NONBLOCKING {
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

void StubPiano::note_on(int note, int velocity) noexcept BDSM_NONBLOCKING {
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

void StubPiano::note_off(int note) noexcept BDSM_NONBLOCKING {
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

void StubPiano::release(Key& k) const noexcept BDSM_NONBLOCKING {
  k.sustained = false;
  k.target = 0.0;
  k.step = -k.env / release_samples_;
}

void StubPiano::release_unheld() noexcept BDSM_NONBLOCKING {
  for (Key& k : keys_) {
    if (k.sounding && !k.held && k.sustained) release(k);
  }
}

// ===========================================================================================================
// A sub-block: the keys' sum, then the output stage
// ===========================================================================================================

int StubPiano::sounding_keys() const noexcept BDSM_NONBLOCKING {
  int n = 0;
  for (const Key& k : keys_) n += k.sounding ? 1 : 0;
  return n;
}

void StubPiano::play_keys(Row& sum, std::size_t len) noexcept BDSM_NONBLOCKING {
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
}

void StubPiano::render(const float* in_l, const float* in_r, float* out_l, float* out_r,
                       int n) noexcept BDSM_NONBLOCKING {
  fresh_ = false;
  Row sum{};
  const auto len = static_cast<std::size_t>(n);
  if (plan_.bound() && run_job(n)) {
    sum = job_sum_;
  } else {
    play_keys(sum, len);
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

// ===========================================================================================================
// The same sum as a job
// ===========================================================================================================

Status StubPiano::build_job() noexcept {
  plan_.reset();  // waits until the last executor's workers are out of the job function; then unbound, empty
  runs_ = {};
  job_arena_.reset();
  if (executor() == nullptr) return Status::ok;
  runs_ = job_arena_.alloc<KeyRun>(kUnits);
  if (job_arena_.failed()) return Status::out_of_memory;
  std::array<rt::SubBlockSpec, kUnits> units{};
  for (std::size_t u = 0; u < runs_.size(); ++u) {
    KeyRun& run = runs_[u];
    run.piano = this;
    run.first = u * static_cast<std::size_t>(kKeysPerUnit);
    run.count = std::min<std::size_t>(kKeysPerUnit, keys_.size() - run.first);
    units[u].kind = rt::SubBlockKind::plain;
    units[u].fn = &StubPiano::play_run;
    units[u].ctx = &run;
    units[u].mix = &StubPiano::mix_run;  // called in this array's order, the keys'
  }
  rt::JobSpec spec;
  spec.max_participants = executor()->max_participants();
  spec.subblocks = units;
  return plan_.init(job_arena_, spec);
}

bool StubPiano::run_job(int n) noexcept BDSM_NONBLOCKING {
  job_sum_.fill(0.0);
  return plan_.run(n, block_participants(), sample_time()) == Status::ok;
}

void StubPiano::play_run(void* ctx, int n, int /*participant*/) noexcept BDSM_NONBLOCKING {
  KeyRun& run = *static_cast<KeyRun*>(ctx);
  StubPiano& piano = *run.piano;
  const auto len = static_cast<std::size_t>(n);
  for (std::size_t j = 0; j < run.count; ++j) {
    const std::size_t k = run.first + j;
    Key& key = piano.keys_[k];
    run.sounded[j] = key.sounding;  // for the mix: the key may fall silent below
    if (!key.sounding) continue;
    const double rc = piano.rot_c_[k];
    const double rs = piano.rot_s_[k];
    double c = key.c;
    double s = key.s;
    double env = key.env;
    // play_keys()'s recurrence, line for line, its product kept in two factors for the mix's fmadd.
    for (std::size_t i = 0; i < len; ++i) {
      if (key.step != 0.0) {
        env += key.step;
        if ((key.step > 0.0 && env >= key.target) || (key.step < 0.0 && env <= key.target)) {
          env = key.target;
          key.step = 0.0;
        }
      }
      run.env[j][i] = env;
      run.s[j][i] = s;
      const double c2 = fmadd(c, rc, -(s * rs));
      const double s2 = fmadd(s, rc, c * rs);
      const double g = fmadd(-0.5, fmadd(c2, c2, s2 * s2), 1.5);
      c = c2 * g;
      s = s2 * g;
    }
    key.c = c;
    key.s = s;
    key.env = env;
    if (key.step == 0.0 && env <= 0.0) key = Key{};
  }
}

void StubPiano::mix_run(void* ctx, int n, int /*participant*/) noexcept BDSM_NONBLOCKING {
  const KeyRun& run = *static_cast<const KeyRun*>(ctx);
  Row& sum = run.piano->job_sum_;
  const auto len = static_cast<std::size_t>(n);
  // One fmadd per key and sample, in key order: the serial chain (stub_piano.hpp's overview).
  for (std::size_t j = 0; j < run.count; ++j) {
    if (!run.sounded[j]) continue;
    for (std::size_t i = 0; i < len; ++i) sum[i] = fmadd(run.env[j][i], run.s[j][i], sum[i]);
  }
}

int StubPiano::on_block_participants(int cap) noexcept BDSM_NONBLOCKING {
  // The sounding keys' time on one participant, over the most that one should take. None sounding gives 0,
  // which the facade takes as 1.
  const double needed = kKeyCostS * static_cast<double>(sounding_keys()) * sample_rate_hz() / kTargetShare;
  return needed < static_cast<double>(cap) ? static_cast<int>(std::ceil(needed)) : cap;
}

}  // namespace bdsm::engine
