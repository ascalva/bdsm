// -- Engine / GrandPiano: building the piano, and the mix of what its microphones hear ----------------------
// OBJECT:    grand_piano.hpp's functions: the piano built for a sample rate, or kept (on_prepare, build); its
//            messages, samples and threads (on_midi, render, on_block_participants); its parameters
//            (on_param); and the sum that the levels among them stand in (mix).
// INVARIANT: at the default levels mix() does the operations of the piano's own sum (Piano::render) on the
//            same numbers in the same order; a piano is only ever replaced after its executor's workers have
//            left it.
// ENFORCED:  test: test_grand_piano.cpp, as grand_piano.hpp says.
// SEE:       grand_piano.hpp (the model of the mix, the levels, sleep and threads, explained there);
//            assemblies/piano.hpp (Piano::process, PianoTelemetry); engine.hpp (when each hook is called).

#include "bdsm/engine/grand_piano.hpp"

#include <cmath>
#include <cstddef>
#include <new>

#include "bdsm/assemblies/live_board.hpp"
#include "bdsm/assemblies/piano_strings.hpp"
#include "bdsm/control/control_layer.hpp"
#include "bdsm/fp.hpp"
#include "bdsm/tables/mode_table.hpp"

namespace bdsm::engine {

namespace {

namespace param = piano::param;

/// A level this close to its target [a factor] has arrived: 240 dB below full scale.
constexpr double kArrived = 1.0e-12;

/// The decimal number that a host's float stands for (the overview's "Digits").
double decimal(float value) noexcept BDSM_NONBLOCKING {
  constexpr double kPlaces = 1.0e6;
  return std::round(static_cast<double>(value) * kPlaces) / kPlaces;
}

/// The factor of a level in decibels.
double factor(double level_db) noexcept BDSM_NONBLOCKING { return std::pow(10.0, level_db / 20.0); }

/// The most decibels that a host can give an entry of the parameter table.
double most_db(int index) noexcept {
  return static_cast<double>(piano::kParams[static_cast<std::size_t>(index)].max);
}

}  // namespace

// ===========================================================================================================
// Off the audio thread: the piano
// ===========================================================================================================

/// The spec as the engine describes its grand, its strings in blocks; what prepare() changes in it, build()
/// does.
PianoSpec GrandPiano::standard_piano(double fs) noexcept {
  PianoSpec spec = default_piano_spec(fs);
  spec.blocks = true;  // 16 samples at a time (ADR-0017), or it would not keep up
  return spec;
}

/// The same bytes at the same place may have another content now, so only two empty ones are the same board.
void GrandPiano::use_live_board(std::span<const std::byte> file) noexcept {
  other_board_ = other_board_ || !(file.empty() && table_.empty());
  table_ = file;
}

/// The piano is built only where the one there is does not fit: that takes a fifth of a second, and two
/// seconds on the live board.
Status GrandPiano::on_prepare(double sample_rate_hz, int /*max_block*/) noexcept {
  // The last executors first, whatever comes: their workers may still look at the piano's last job.
  if (has_piano()) with_piano([](auto& piano) { piano.unbind_executor(); });
  if (live_ != nullptr) live_->unbind_board_executor();
  ahead_bound_ = false;
  const int threads = executor() != nullptr ? executor()->max_participants() : 0;
  // A host prepares often: with every change of its buffer, before every render. The piano depends on the
  // rate and the board alone (and on how many threads its jobs have room for), so most of these find it built
  // already.
  const bool fits =
      has_piano() && !other_board_ && with_piano([&](const auto& piano) {
        return piano.ready() && piano.spec().fs == sample_rate_hz && piano.spec().max_participants >= threads;
      });
  if (!fits) {
    if (const Status s = build(sample_rate_hz, threads); s != Status::ok) {
      piano_.reset();
      live_.reset();
      return s;
    }
    other_board_ = false;
  }
  smooth_ = 1.0 - std::exp(-1.0 / (kSmoothingS * sample_rate_hz));
  on_reset();
  return Status::ok;
}

/// The spec with the gains that its sleep goes by, the strings' table, the memory, the piano.
Status GrandPiano::build(double sample_rate_hz, int threads) noexcept {
  // The old piano goes before the new one comes, so that there is never memory for two. The piano first: it
  // stands on the arena.
  piano_.reset();
  live_.reset();
  arena_.reset();

  PianoSpec spec = spec_of_(sample_rate_hz);
  spec.max_participants = threads;
  // What it decides its sleep by: the largest gains that the levels can reach (the overview's "Levels and
  // sleep"). In the mix below neither has a part.
  spec.output_gain = factor(most_db(param::output_gain_db));
  spec.case_gain = factor(most_db(param::case_noise_level_db));
  spec.sleep_bound_dbfs -= most_db(param::high_band_level_db);

  // The strings' table is needed while the piano is built and no longer.
  if (invalid_field(spec) != nullptr) return Status::invalid_argument;
  HeapArena table_memory(PianoStringTable::required_bytes(spec));
  PianoStringTable strings;
  if (const Status s = make_piano_strings(spec, table_memory, strings); s != Status::ok) return s;
  controls_ = spec.control.params;  // for what no parameter of the table sets; the facade replays the rest
  full_scale_ = spec.mic_gain_per_pa;
  if (!table_.empty()) return build_live(spec, strings);

  const std::size_t bytes = Piano<sample_t>::required_bytes(spec, strings);
  if (bytes == 0) return Status::invalid_argument;
  arena_.reset(new (std::nothrow) HeapArena(bytes));
  piano_.reset(new (std::nothrow) Piano<sample_t>);
  if (arena_ == nullptr || piano_ == nullptr) return Status::out_of_memory;
  return piano_->init(*arena_, spec, strings);
}

/// The board from its table at this rate, for as long as the piano is built; then the piano, which takes what
/// it needs of it.
Status GrandPiano::build_live(PianoSpec& spec, const PianoStringTable& strings) noexcept {
  ModeTable table;
  if (table.open(table_) != Status::ok) return Status::invalid_argument;
  const std::size_t board_bytes = LiveBoard::required_bytes(table);
  if (board_bytes == 0) return Status::invalid_argument;
  HeapArena board_memory(board_bytes);
  LiveBoard board;
  if (const Status s = board.init(board_memory, table, spec.fs); s != Status::ok) return s;

  spec.blocks = true;                 // the only way in which this board keeps up
  spec.high_band = spec.fdn = false;  // it has modes for what these stand for
  spec.board_ahead = kBlocksAhead;
  spec.board_participants = 1 + kMostThreadsAhead;
  spec.mic_gain_per_pa *= kLiveLevel;  // the sleep goes by it, too
  full_scale_ = spec.mic_gain_per_pa;
  const std::size_t bytes = LivePiano::required_bytes(spec, strings, board);
  if (bytes == 0) return Status::invalid_argument;
  arena_.reset(new (std::nothrow) HeapArena(bytes));
  live_.reset(new (std::nothrow) LivePiano);
  if (arena_ == nullptr || live_ == nullptr) return Status::out_of_memory;
  return live_->init(*arena_, spec, strings, board);
}

// ===========================================================================================================
// On the audio thread: messages, levels and samples
// ===========================================================================================================

/// `fresh_` then lets every level jump until the first sample: nothing sounds that could click.
void GrandPiano::on_reset() noexcept BDSM_NONBLOCKING {
  if (has_piano()) with_piano([](auto& piano) { piano.reset(); });
  settle_levels();
  fresh_ = true;
}

/// A call of process() with the message and without samples.
void GrandPiano::on_midi(const MidiMessage& m) noexcept BDSM_NONBLOCKING {
  TimedMidi now;
  now.size = m.size;
  for (std::size_t i = 0; i < m.bytes.size(); ++i) now.bytes[i] = m.bytes[i];
  // No samples: it acts at the piano's present one.
  with_piano([&](auto& piano) { piano.process(&now, 1, nullptr, nullptr, 0); });
}

/// The four levels of the mix, as factors, and the ten numbers that the piano itself goes by.
void GrandPiano::on_param(int index, float value) noexcept BDSM_NONBLOCKING {
  const double v = decimal(value);
  switch (index) {
    // The levels of the mix, which are this file's.
    case param::output_gain_db:
      gain_.target = factor(v);
      break;
    case param::high_band_level_db:
      high_band_.target = factor(v);
      break;
    case param::case_noise_level_db:
      knocks_.target = factor(v);
      break;
    case param::sidechain_monitor:
      monitor_.target = v >= 0.5 ? 1.0 : 0.0;
      break;
    // How velocities become speeds and times, and what the sostenuto catches: one set of numbers, given
    // whole.
    case param::touch_gamma:
      controls_.touch.gamma = v;
      break;
    case param::hammer_speed_min_mps:
      controls_.touch.v_min_mps = v;
      break;
    case param::hammer_speed_max_mps:
      controls_.touch.v_max_mps = v;
      break;
    case param::damper_ramp_min_s:
      controls_.release.fast_s = v;
      break;
    case param::damper_ramp_max_s:
      controls_.release.slow_s = v;
      break;
    case param::sostenuto_mode:
      controls_.sostenuto_mode = v >= 0.5 ? SostenutoMode::keys_down : SostenutoMode::mechanical;
      break;
    // Where the pedal lifts, how soft the shifted hammer is, how strong the dampers are.
    case param::half_pedal_bite:
      half_pedal_.bite = v;
      give_half_pedal();
      break;
    case param::half_pedal_width:
      half_pedal_.width = v;
      give_half_pedal();
      break;
    case param::una_corda_felt_scale:
      with_piano([&](auto& piano) { (void)piano.set_una_corda_felt(v); });
      break;
    case param::damper_strength_scale:
      with_piano([&](auto& piano) { (void)piano.set_damper_strength(v); });
      break;
    default:
      return;  // a reserved entry, or what the next prepare() goes by: the facade keeps it
  }
  with_piano([&](auto& piano) { (void)piano.set_control_params(controls_); });
  if (fresh_) settle_levels();
}

/// The pedal's curve as the two parameters have it, the bite moved inwards where the curve would not fit
/// between the pedal's ends.
void GrandPiano::give_half_pedal() noexcept BDSM_NONBLOCKING {
  LiftCurve curve = half_pedal_;
  const double half = 0.5 * curve.width;  // at most half the travel: the parameter ends at 1
  curve.bite = std::fmin(std::fmax(curve.bite, half), 1.0 - half);
  with_piano([&](auto& piano) { (void)piano.set_half_pedal(curve); });
}

/// now + a (target - now), and the target itself once it is as good as there.
double GrandPiano::Level::step(double a) noexcept BDSM_NONBLOCKING {
  now = fmadd(target - now, a, now);
  if (std::fabs(target - now) < kArrived) now = target;
  return now;
}

/// Each level's `now` is its target.
void GrandPiano::settle_levels() noexcept BDSM_NONBLOCKING {
  for (Level* const level : {&gain_, &high_band_, &knocks_, &monitor_}) level->now = level->target;
}

/// bind_executor() has been here since the last prepare().
bool GrandPiano::has_jobs() const noexcept BDSM_NONBLOCKING {
  return has_piano() && with_piano([](const auto& piano) { return piano.executor_bound(); });
}

/// One thread for a piano that is asleep and has no message waiting; else as many as the front end allows.
int GrandPiano::on_block_participants(int cap) noexcept BDSM_NONBLOCKING {
  const bool asleep = with_piano([](const auto& piano) { return piano.asleep(); });
  return asleep && queued_events() == 0 ? 1 : cap;
}

/// The piano writes its parts into stems_ and nothing to the outputs; the last sum is mix()'s.
void GrandPiano::render(const float* in_l, const float* in_r, float* out_l, float* out_r,
                        int n) noexcept BDSM_NONBLOCKING {
  fresh_ = false;
  PianoTelemetry record;
  for (std::size_t j = 0; j < 2; ++j) {
    record.board[j] = stems_.board[j].data();
    record.fdn[j] = stems_.high_band[j].data();
    record.case_noise[j] = stems_.knocks[j].data();
  }
  // The block's own numbers of threads, one if an executor refused the block. (Without an executor the piano
  // refuses the number, and steps on this thread as it would anyway.)
  with_piano([&](auto& piano) { (void)piano.set_job_participants(block_participants()); });
  if (live_ != nullptr) live_->set_board_participants(block_participants_ahead());
  with_piano([&](auto& piano) { piano.process(nullptr, 0, nullptr, nullptr, n, &record); });
  mix(in_l, in_r, out_l, out_r, n);
}

/// Sample by sample: the four levels one step on, the overview's sum in double, one rounding to float.
void GrandPiano::mix(const float* in_l, const float* in_r, float* out_l, float* out_r,
                     int n) noexcept BDSM_NONBLOCKING {
  // The sidechain is read only while some of it is heard: a host's channel that is not a number must not
  // reach the output through a monitor that is off.
  const bool side = in_l != nullptr && in_r != nullptr && (monitor_.now != 0.0 || monitor_.target != 0.0);
  for (std::size_t i = 0; i < static_cast<std::size_t>(n); ++i) {
    const double g = gain_.step(smooth_);
    const double h = high_band_.step(smooth_);
    const double c = knocks_.step(smooth_);
    const double m = monitor_.step(smooth_);
    const double full = full_scale_ * g;
    // The piano's own order: the board and the network, then the case, then the gain. At h = c = 1 a fused
    // multiply-add is a plain addition, so the bits are the piano's.
    double l = fmadd(h, stems_.high_band[0][i], stems_.board[0][i]);
    double r = fmadd(h, stems_.high_band[1][i], stems_.board[1][i]);
    l = full * fmadd(c, stems_.knocks[0][i], l);
    r = full * fmadd(c, stems_.knocks[1][i], r);
    if (side) {
      l = fmadd(g * m, static_cast<double>(in_l[i]), l);
      r = fmadd(g * m, static_cast<double>(in_r[i]), r);
    }
    out_l[i] = static_cast<float>(l);
    out_r[i] = static_cast<float>(r);
  }
}

}  // namespace bdsm::engine
