// -- Engine / GrandPiano: building the piano, and the mix of what its microphones hear ----------------------
// OBJECT:    grand_piano.hpp's functions: the piano built for a sample rate, or kept (on_prepare, make); its
//            messages, samples and threads (on_midi, render, on_block_participants); its parameters
//            (on_param); the sum that the levels among them stand in (mix); and another piano in the place of
//            the one that plays (ask_for, change; leave and take_up on the audio thread).
// INVARIANT: at the default levels mix() does the operations of the piano's own sum (Piano::render) on the
//            same numbers in the same order; a piano is only ever replaced after its executor's workers have
//            left it, and while the audio thread is in no process() or has said that it has left it.
// ENFORCED:  test: test_grand_piano.cpp and test_grand_change.cpp, as grand_piano.hpp says.
// SEE:       grand_piano.hpp (the model of the mix, the levels, sleep, threads and the change, explained
//            there); change_over.hpp (whose the piano is); assemblies/piano.hpp (Piano::process,
//            PianoTelemetry); engine.hpp (when each hook is called).

#include "bdsm/engine/grand_piano.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstddef>
#include <new>
#include <utility>

#include "bdsm/assemblies/bridge_pull.hpp"
#include "bdsm/assemblies/live_board.hpp"
#include "bdsm/assemblies/piano_model.hpp"
#include "bdsm/assemblies/piano_strings.hpp"
#include "bdsm/assemblies/piano_tables.hpp"
#include "bdsm/control/control_layer.hpp"
#include "bdsm/control/midi.hpp"
#include "bdsm/fp.hpp"
#include "bdsm/tables/loop_table.hpp"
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

/// i as an index.
constexpr std::size_t at(int i) noexcept { return static_cast<std::size_t>(i); }

/// A controller's message, at the piano's present sample.
TimedMidi controller(int channel, int number, int value) noexcept BDSM_NONBLOCKING {
  TimedMidi m;
  m.size = 3;
  m.bytes[0] = static_cast<std::uint8_t>(0xB0 | channel);
  m.bytes[1] = static_cast<std::uint8_t>(number);
  m.bytes[2] = static_cast<std::uint8_t>(value);
  return m;
}

/// The engine's message as a piano takes it, for the present sample.
TimedMidi for_the_piano(const MidiMessage& m) noexcept BDSM_NONBLOCKING {
  TimedMidi now;
  now.size = m.size;
  for (std::size_t i = 0; i < m.bytes.size(); ++i) now.bytes[i] = m.bytes[i];
  return now;
}

}  // namespace

// ===========================================================================================================
// Off the audio thread: the piano
// ===========================================================================================================

/// The spec as the engine describes its grand, its strings in blocks; what prepare() changes in it, make()
/// does.
PianoSpec GrandPiano::standard_piano(double fs) noexcept {
  PianoSpec spec = default_piano_spec(fs);
  spec.blocks = true;  // 16 samples at a time (ADR-0017), or it would not keep up
  return spec;
}
/// Likewise.
PianoSpec GrandPiano::concert_piano(double fs) noexcept {
  PianoSpec spec = default_piano_spec(fs, PianoModel::grand_274);
  spec.blocks = true;
  return spec;
}

/// A live board's table lists the strings key by key from the bass on (LiveBoard::invalid_table_field), so
/// the piano's own list, made in that order, has to be the same.
const char* GrandPiano::misfit(std::span<const std::byte> live, PianoModel model) noexcept {
  ModeTable table;
  if (table.open(live) != Status::ok) return "the file";
  if (const char* const bad = LiveBoard::invalid_table_field(table); bad != nullptr) return bad;
  const TableArray note = table.find("string.note");
  constexpr double kAnyRateHz = 48000.0;  // how many strings a key has doesn't depend on it
  std::size_t row = 0;
  for (int k = 0; k < PianoSpec::kKeys; ++k) {
    const int its = PianoSpec::kLowestNote + k;
    for (int left = default_piano_key(its, kAnyRateHz, model).unison; left > 0; --left, ++row)
      if (row >= note.rows || note.byte(row) != its) return "string.note";
  }
  return row == note.rows ? nullptr : "string.note";
}

/// The same bytes at the same place may have another content now, so only two empty ones are the same board.
void GrandPiano::use_live_board(std::span<const std::byte> file) noexcept {
  if (!file.empty() || !next_.board.empty()) ++next_.ground;
  next_.board = file;
}

/// As with the live board.
void GrandPiano::use_full_board(std::span<const std::byte> file) noexcept {
  if (!file.empty() || !next_.full.empty()) ++next_.ground;
  next_.full = file;
}

/// As with the board: only no microphones before and after are the same ones.
void GrandPiano::use_microphones(std::span<const std::byte> board, std::span<const std::byte> air) noexcept {
  if (!board.empty() || !next_.mic_board.empty()) ++next_.ground;
  next_.mic_board = board, next_.mic_air = air;
}

/// The same number that give() makes of the parameter, or the piano would not know it again.
void GrandPiano::use_dampers(float strength_scale) noexcept { next_.dampers = decimal(strength_scale); }

/// Likewise.
void GrandPiano::use_una_corda(float felt_scale) noexcept { next_.felt = decimal(felt_scale); }

/// A copy: whoever has it may change it.
void GrandPiano::use_tuning(const PianoTuning* tuning) noexcept {
  next_.tuned = tuning != nullptr;
  if (tuning != nullptr) next_.tuning = *tuning;
}

/// Kept for the microphones to come, and given to those that there are.
void GrandPiano::set_mic_rig(const MicRig& rig) noexcept {
  rig_ = rig;
  if (mics_ != nullptr) mics_->arrange(rig);
}

/// The workers may still look at the piano's last job. On the live board the microphones' job stands behind
/// the board's, so it goes before that. In a piano on the full one they are at home, and stay.
void GrandPiano::let_go() noexcept {
  if (mics_ != nullptr && piano_.live != nullptr) mics_->leave();
  if (has_piano()) with_piano([](auto& piano) { piano.unbind_executor(); });
  if (piano_.live != nullptr) piano_.live->unbind_board_executor();
  ahead_bound_ = false;
}

/// A host prepares often: with every change of its buffer, before every render. The piano is built only where
/// the one there is does not fit: that takes a fifth of a second, and two seconds on the live board.
Status GrandPiano::on_prepare(double sample_rate_hz, int /*max_block*/) noexcept {
  // The last executors first, whatever comes; and a change that was under way is over.
  let_go();
  bind_again_ = nullptr, bind_ahead_again_ = nullptr;
  change_.prepare(sample_rate_hz);
  next_.fs = sample_rate_hz;
  next_.threads = executor() != nullptr ? executor()->max_participants() : 0;
  if (!serves(piano_, next_)) {
    // The old piano goes before the new one comes, so that there is never memory for two. The microphones
    // first, which hear it.
    mics_.reset();
    piano_.drop();
    if (const Status s = make(next_, piano_, &rig_, &mics_); s != Status::ok) {
      mics_.reset();
      piano_.drop();
      return s;
    }
  }
  controls_ = piano_.touch;  // for what no parameter of the table sets; the facade replays the rest
  full_scale_ = piano_.full_scale;
  say_how_long();
  keep_memory(next_.keeper);  // the piano may be a new one
  smooth_ = 1.0 - std::exp(-1.0 / (kSmoothingS * sample_rate_hz));
  on_reset();
  return Status::ok;
}

/// All that a piano is made from but the strings' tensions.
bool GrandPiano::alike(const Order& a, const Order& b) noexcept {
  return a.spec_of == b.spec_of && a.fs == b.fs && a.threads == b.threads && a.dampers == b.dampers &&
         a.felt == b.felt && a.ground == b.ground;
}

/// It may have room for more threads than there are; and the strength of its dampers, or the softness of a
/// felt, counts only where that is built into its strings.
bool GrandPiano::serves(const Made& made, const Order& wanted) noexcept {
  const Order& has = made.order;
  if (!made.ready() || has.spec_of != wanted.spec_of || has.fs != wanted.fs || has.ground != wanted.ground ||
      has.threads < wanted.threads || has.tuned != wanted.tuned ||
      (has.tuned && !same_tuning(has.tuning, wanted.tuning)))
    return false;
  if (made.full != nullptr) return has.dampers == wanted.dampers && has.felt == wanted.felt;
  const bool built_in =
      made.live != nullptr ? made.live->spec().own_partials : made.simple->spec().own_partials;
  return !built_in || has.dampers == wanted.dampers;
}

/// The memory that the piano is built in, and its own object: some MB of keys that rest like their strings.
void GrandPiano::Made::keep(rt::MemoryKeeper* keeper) noexcept {
  order.keeper = keeper;
  if (arena != nullptr) (void)arena->keep(keeper);
  if (full != nullptr) {
    full->keep(keeper);
    (void)kept.keep(keeper, full.get(), sizeof(FullGrand));
  } else if (live != nullptr) {
    (void)kept.keep(keeper, live.get(), sizeof(LivePiano));
  } else {
    (void)kept.keep(keeper, simple.get(), sizeof(Piano<sample_t>));  // or nothing, where there is none
  }
}

/// Of the piano, and of those that hear it.
void GrandPiano::keep_memory(rt::MemoryKeeper* keeper) noexcept {
  next_.keeper = keeper;
  piano_.keep(keeper);
  if (mics_ != nullptr) mics_->keep(keeper);
}

/// Nothing is freed on the way.
void GrandPiano::Made::swap(Made& other) noexcept {
  std::swap(order, other.order);
  std::swap(touch, other.touch);
  std::swap(full_scale, other.full_scale);
  arena.swap(other.arena);
  simple.swap(other.simple);
  live.swap(other.live);
  full.swap(other.full);
  kept.swap(other.kept);
}

/// Without microphones: those that there are will hear it. And in its blocks already: else the audio thread
/// would take it there in its first block, alone, which on the live board is 4 ms of work on top of the
/// block's own, and that block would come too late. Kept in place from here on: it may wait a while before it
/// plays.
Status GrandPiano::make(const Order& order, Made& made) noexcept {
  if (const Status s = make(order, made, nullptr, nullptr); s != Status::ok) return s;
  if (made.live != nullptr) (void)made.live->enter_blocks();
  if (made.simple != nullptr) (void)made.simple->enter_blocks();
  made.keep(order.keeper);
  return Status::ok;
}

/// The spec in its tuning and with the gains that its sleep goes by, the strings' table, the memory, the
/// piano.
Status GrandPiano::make(const Order& order, Made& made, const MicRig* rig,
                        std::unique_ptr<GrandMicrophones>* mics) noexcept {
  made.drop();
  made.order = order;
  if (order.spec_of == nullptr) return Status::invalid_argument;  // of an engine without a piano
  PianoSpec spec = order.spec_of(order.fs);
  if (order.tuned) {
    TunedPiano tuned;  // what came of it is for whoever chose the tuning, who has asked already
    if (const Status s = tune_piano(spec, order.tuning, tuned); s != Status::ok) return s;
  }
  spec.max_participants = order.threads;
  spec.own_partials_strength = order.dampers;
  if (!order.full.empty()) spec.damper_strength *= order.dampers, spec.una_corda_felt_scale = order.felt;
  // What it decides its sleep by: the largest gains that the levels can reach (the overview's "Levels and
  // sleep"). In the mix below neither has a part.
  spec.output_gain = factor(most_db(param::output_gain_db));
  spec.case_gain = factor(most_db(param::case_noise_level_db));
  spec.sleep_bound_dbfs -= most_db(param::high_band_level_db);
  if (with_microphones(order)) spec.sleep_bound_dbfs -= kMicsCloserDb;

  if (invalid_field(spec) != nullptr) return Status::invalid_argument;
  made.touch = spec.control.params;
  if (!order.board.empty()) return make_on_computed(spec, made, rig, mics);
  if (!order.full.empty()) return Status::invalid_argument;  // which needs the other one as well

  // The strings' table is needed while the piano is built and no longer.
  HeapArena table_memory(PianoStringTable::required_bytes(spec));
  PianoStringTable strings;
  if (const Status s = make_piano_strings(spec, table_memory, strings); s != Status::ok) return s;
  made.full_scale = spec.mic_gain_per_pa;
  const std::size_t bytes = Piano<sample_t>::required_bytes(spec, strings);
  if (bytes == 0) return Status::invalid_argument;
  made.arena.reset(new (std::nothrow) HeapArena(bytes));
  made.simple.reset(new (std::nothrow) Piano<sample_t>);
  if (made.arena == nullptr || made.simple == nullptr) return Status::out_of_memory;
  return made.simple->init(*made.arena, spec, strings);
}

/// The small live board from its table at this rate, for as long as the piano is built; the strings, set by
/// how this board pulls them; the piano, which takes what it needs of both, or of the strings and the full
/// board; and who hears it.
Status GrandPiano::make_on_computed(PianoSpec& spec, Made& made, const MicRig* rig,
                                    std::unique_ptr<GrandMicrophones>* mics) noexcept {
  const Order& order = made.order;
  const bool full = !order.full.empty();
  if (full && !with_microphones(order)) return Status::invalid_argument;  // nobody would hear it
  ModeTable table;
  if (table.open(order.board) != Status::ok) return Status::invalid_argument;
  const std::size_t board_bytes = LiveBoard::required_bytes(table);
  if (board_bytes == 0) return Status::invalid_argument;
  HeapArena board_memory(board_bytes);
  LiveBoard board;
  if (const Status s = board.init(board_memory, table, spec.fs); s != Status::ok) return s;

  BridgePull pull;  // nobody asks for it
  if (const Status s = tune_on_board(spec, board, pull); s != Status::ok) return s;
  HeapArena table_memory(PianoStringTable::required_bytes(spec));
  PianoStringTable strings;
  if (const Status s = make_piano_strings(spec, table_memory, strings); s != Status::ok) return s;

  spec.high_band = spec.fdn = false;   // either board has modes for what these stand for
  spec.mic_gain_per_pa *= kLiveLevel;  // the sleep goes by it, too
  made.full_scale = spec.mic_gain_per_pa;
  if (with_microphones(order)) made.full_scale = spec.mic_gain_per_pa / kLiveLevel * kMicsLevel;
  const Status s = full ? make_full(spec, strings, board, made) : make_live(spec, strings, board, made);
  if (s != Status::ok || mics == nullptr || !with_microphones(order)) return s;

  // The movable microphones, which want the board's points as long as it is there.
  mics->reset(new (std::nothrow) GrandMicrophones);
  if (*mics == nullptr) return Status::out_of_memory;
  if (full) return (*mics)->init(*made.full, board, order.board, order.mic_board, order.mic_air, *rig);
  return (*mics)->init(*made.live, board, order.board, order.mic_board, order.mic_air, *rig,
                       1 + kMostThreadsAhead);
}

/// Piano, with the board's modes some blocks ahead of its strings.
Status GrandPiano::make_live(PianoSpec& spec, const PianoStringTable& strings, const LiveBoard& small,
                             Made& made) noexcept {
  spec.blocks = true;  // the only way in which this board keeps up
  spec.board_ahead = kBlocksAhead;
  spec.board_participants = 1 + kMostThreadsAhead;
  const std::size_t bytes = LivePiano::required_bytes(spec, strings, small);
  if (bytes == 0) return Status::invalid_argument;
  made.arena.reset(new (std::nothrow) HeapArena(bytes));
  made.live.reset(new (std::nothrow) LivePiano);
  if (made.arena == nullptr || made.live == nullptr) return Status::out_of_memory;
  return made.live->init(*made.arena, spec, strings, small);
}

/// The table is needed while the piano is built and no longer, as the small one is.
Status GrandPiano::make_full(const PianoSpec& spec, const PianoStringTable& strings, const LiveBoard& small,
                             Made& made) noexcept {
  ModeTable file;
  LoopTable table;
  if (file.open(made.order.full) != Status::ok || table.open(file) != Status::ok)
    return Status::invalid_argument;
  made.full.reset(new (std::nothrow) FullGrand);
  if (made.full == nullptr) return Status::out_of_memory;
  return made.full->init(spec, strings, table, small, made.order.threads);
}

// ===========================================================================================================
// Off the audio thread, while it plays: another piano
// ===========================================================================================================

/// The present piano's order, so that everything but the tuning is alike.
GrandPiano::Order GrandPiano::order(const PianoTuning* tuning) const noexcept {
  Order order = piano_.order;
  order.tuned = tuning != nullptr;
  if (tuning != nullptr) order.tuning = *tuning;
  return order;
}

/// A piano that doesn't fit is refused here, as long as the old one still plays.
Status GrandPiano::ask_for(const Made& made) noexcept {
  if (!prepared()) return Status::not_ready;
  if (!made.ready() || !alike(made.order, piano_.order)) return Status::invalid_argument;
  return change_.ask() ? Status::ok : Status::not_ready;
}

/// The new piano gets what a prepare() gives one, in the same order: its place, its parameters, its threads.
/// The levels are not touched, the audio thread moves them on. The parameters are those of the moment at
/// which it left; what has been turned since then it hands on itself.
Status GrandPiano::change(Made& made) noexcept {
  if (!change_.has_left()) return Status::not_ready;
  if (!made.ready() || !alike(made.order, piano_.order)) return Status::invalid_argument;
  let_go();
  piano_.swap(made);
  piano_.keep(next_.keeper);  // nothing to do, unless the keeper is another one since the order was given
  next_.tuned = piano_.order.tuned, next_.tuning = piano_.order.tuning;
  if (mics_ != nullptr && piano_.full != nullptr)
    mics_->move_to(*piano_.full);
  else if (mics_ != nullptr)
    mics_->move_to(*piano_.live);
  controls_ = piano_.touch;
  for (int i = 0; i < param::count; ++i) give(i, left_with_[at(i)]);
  Status bound = Status::ok;
  if (bind_again_ != nullptr) bound = (this->*bind_again_)(*executor());
  if (bind_ahead_again_ != nullptr)
    if (const Status s = (this->*bind_ahead_again_)(*ahead()); s != Status::ok) bound = s;
  change_.give_back();
  return bound;
}

/// The audio thread's part is done for it: nothing sounds that could click. What can be refused is refused
/// first, for a piano that has been left is silent until another one comes.
Status GrandPiano::change_now(Made& made) noexcept {
  if (!prepared()) return Status::not_ready;
  if (!made.ready() || !alike(made.order, piano_.order)) return Status::invalid_argument;
  if (change_.is_back()) take_up();               // the last one, for which no block has come
  if (change_.asked() || change_.ask()) leave();  // else it has been left already
  return change(made);
}

/// What it was made from says so.
bool GrandPiano::has_tuning(const PianoTuning* tuning) const noexcept {
  const Order& has = piano_.order;
  return has_piano() && has.tuned == (tuning != nullptr) && (!has.tuned || same_tuning(has.tuning, *tuning));
}

// ===========================================================================================================
// On the audio thread: messages, levels and samples
// ===========================================================================================================

/// `fresh_` then lets every level jump until the first sample: nothing sounds that could click. A piano that
/// the audio thread has left is not its to reset, and the one that comes is at rest.
void GrandPiano::on_reset() noexcept BDSM_NONBLOCKING {
  if (!change_.gone()) {
    if (has_piano()) with_piano([](auto& piano) { piano.reset(); });
    if (mics_ != nullptr) mics_->reset();
  }
  change_.forget();
  settle_levels();
  fresh_ = true;
}

/// A call of process() with the message and without samples.
void GrandPiano::on_midi(const MidiMessage& m) noexcept BDSM_NONBLOCKING {
  const TimedMidi now = for_the_piano(m);
  if (plays_ahead()) return;  // it was sent with the samples it falls into, also if a change has come since
  if (change_.waits()) return change_.keep(now);
  // No samples: it acts at the piano's present one.
  with_piano([&](auto& piano) { piano.process(&now, 1, nullptr, nullptr, 0); });
}

/// The levels of the mix are this file's and go on through a change of the piano.
GrandPiano::Level* GrandPiano::level_of(int index) noexcept BDSM_NONBLOCKING {
  switch (index) {
    case param::output_gain_db:
      return &gain_;
    case param::high_band_level_db:
      return &high_band_;
    case param::case_noise_level_db:
      return &knocks_;
    case param::sidechain_monitor:
      return &monitor_;
    default:
      return nullptr;
  }
}

/// The four levels of the mix, as factors; the rest is given to the piano, if it is not about to go.
void GrandPiano::on_param(int index, float value) noexcept BDSM_NONBLOCKING {
  given_[at(index)] = value;
  if (Level* const level = level_of(index); level != nullptr) {
    const double v = decimal(value);
    level->target = level != &monitor_ ? factor(v) : v >= 0.5 ? 1.0 : 0.0;
    if (fresh_) settle_levels();
  } else if (!change_.waits()) {
    give(index, value);
  }
}

/// The ten numbers that the piano itself goes by, and its microphones' sixteen. Anything else is not for
/// them. (One on the full board has two of the ten built in, and lets them pass.)
void GrandPiano::give(int index, float value) noexcept BDSM_NONBLOCKING {
  const double v = decimal(value);
  turned_ = true;
  switch (index) {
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
      // A microphone's, or a level, or a reserved entry, or what the next prepare() goes by.
      if (index >= param::mic_a1_level_db && index < param::mic_end && mics_ != nullptr)
        set_microphone(index - param::mic_a1_level_db, v);
      return;
  }
  with_piano([&](auto& piano) { (void)piano.set_control_params(controls_); });
}

/// The table has the microphones' entries one microphone after the other, and there are as many as it knows.
void GrandPiano::set_microphone(int entry, double v) noexcept BDSM_NONBLOCKING {
  static_assert(param::kMics == GrandMicrophones::kMics);
  const int m = entry / param::mic_entries;
  switch (entry % param::mic_entries) {
    case param::mic_level_db:
      return mics_->set_level(m, factor(v));
    case param::mic_pan:
      return mics_->set_pan(m, v);
    case param::mic_trim_ms:
      return mics_->set_trim(m, 1e-3 * v);
    default:
      return mics_->set_mute(m, v >= 0.5);
  }
}

/// The pedal's curve as the two parameters have it, the bite moved inwards where the curve would not fit
/// between the pedal's ends.
void GrandPiano::give_half_pedal() noexcept BDSM_NONBLOCKING {
  LiftCurve curve = half_pedal_;
  const double half = 0.5 * curve.width;  // at most half the travel: the parameter ends at 1
  curve.bite = std::fmin(std::fmax(curve.bite, half), 1.0 - half);
  with_piano([&](auto& piano) { (void)piano.set_half_pedal(curve); });
}

/// A piano that the audio thread has left is not its to touch: the next one hears of it in take_up().
void GrandPiano::linger_for(double seconds) noexcept BDSM_NONBLOCKING {
  linger_s_ = seconds;
  if (may_ask()) say_how_long();
}

/// The two on computed boards do.
void GrandPiano::say_how_long() noexcept BDSM_NONBLOCKING {
  if (piano_.live != nullptr) piano_.live->linger_for(linger_s_);
  if (piano_.full != nullptr) piano_.full->linger_for(linger_s_);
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

/// bind_executor() has been here since the last prepare(). While the audio thread has no piano there is
/// nothing to share, and its executors' blocks stay closed.
bool GrandPiano::has_jobs() const noexcept BDSM_NONBLOCKING {
  return may_ask() && has_piano() && with_piano([](const auto& piano) { return piano.executor_bound(); });
}

/// One thread for a piano that is asleep and has no message waiting; else as many as the front end allows.
int GrandPiano::on_block_participants(int cap) noexcept BDSM_NONBLOCKING {
  const bool asleep = with_piano([](const auto& piano) { return piano.asleep(); });
  return asleep && queued_events() == 0 ? 1 : cap;
}

/// Asked once a block, before anything in it. The microphones hear on for three seconds after the piano has
/// fallen asleep, and a table may fade in at any time.
int GrandPiano::on_block_participants_ahead(int cap) noexcept BDSM_NONBLOCKING {
  new_block_ = true;
  return mics_ != nullptr && mics_->awake() ? cap : on_block_participants(cap);
}

/// The two others have done everything when process() returns.
void GrandPiano::finish() const noexcept BDSM_NONBLOCKING {
  if (may_ask() && piano_.full != nullptr) piano_.full->finish();
}

/// A piano that sleeps has been cleared: nobody needs to look. Nor may anybody while another one is made in
/// its place.
int GrandPiano::partial_energies(int key, std::span<double> to) const noexcept BDSM_NONBLOCKING {
  finish();
  if (may_ask() && has_piano() && with_piano([](const auto& piano) { return !piano.asleep(); }))
    return with_piano([&](const auto& piano) { return piano.partial_energies(key, to); });
  std::fill(to.begin(), to.end(), 0.0);
  return 0;
}

/// The change goes from tick to tick, so that nothing of it falls between two samples of one of the piano's
/// blocks: the fade begins at one, the old piano is left at one, and the new one's own ticks fall on the
/// facade's again.
void GrandPiano::on_control_tick() noexcept BDSM_NONBLOCKING {
  if (change_.gone()) {
    if (!may_take_up()) return;
    take_up();
  } else if (change_.fading()) {
    if (change_.faded()) return leave();
  } else if (change_.asked() && !plays_ahead()) {
    // Not before: the messages up to there are this piano's. A piano that sleeps has nothing to fade, once
    // its microphones have rung out.
    const bool asleep = with_piano([](const auto& piano) { return piano.asleep(); });
    if (asleep && (mics_ == nullptr || !mics_->awake())) return leave();
    change_.begin_fade();
  }
  if (mics_ != nullptr) mics_->tick();
  turned_ = false;
}

/// The pedals first, as the messages that bring another piano there. The sostenuto goes before the others: it
/// holds the dampers that are up when it goes down, and of those there are none now. Then, if the piano goes
/// in blocks, the messages that it has not come to.
void GrandPiano::leave() noexcept BDSM_NONBLOCKING {
  if (piano_.full != nullptr) piano_.full->finish();  // or another thread may be moving the pedals
  with_piano([&](const auto& piano) {
    const ControlSpec& control = piano.spec().control;
    const int channel = std::countr_zero(control.channel_mask) & 15;
    for (const bool sostenuto : {true, false})
      for (int i = 0; i < control.num_pedals; ++i) {
        const PedalSpec& pedal = control.pedals[i];
        const int value = piano.control().pedal_value(i);
        if ((pedal.role == PedalRole::sostenuto) == sostenuto && value > 0)
          change_.keep_pedal(controller(channel, pedal.controller, value));
      }
  });
  if (piano_.full != nullptr) {
    const int since = change_.kept();  // those that came when it was asked to go
    piano_.full->take_back([this](const TimedMidi& m) noexcept BDSM_NONBLOCKING { change_.keep(m); });
    change_.put_last_first(since);
  }
  for (auto* const part : {&stems_.board, &stems_.high_band, &stems_.knocks})
    for (Stems::Row& row : *part) row.fill(0.0);  // what mix() finds until another piano plays
  left_with_ = given_;
  blocks_ = opened_blocks() + refused_blocks();
  change_.leave();
}

/// The facade opens an executor's block at the start of a process(), and none while there was no piano.
bool GrandPiano::may_take_up() const noexcept BDSM_NONBLOCKING {
  if (!change_.is_back()) return false;
  return !with_piano([](const auto& piano) { return piano.executor_bound(); }) ||
         opened_blocks() + refused_blocks() != blocks_;
}

/// change() has given the new piano the parameters as they were when the old one was left; here come those
/// that have moved since then, how long it is to linger, the pedals, and what the player has done.
void GrandPiano::take_up() noexcept BDSM_NONBLOCKING {
  change_.take_up();
  say_how_long();
  for (int i = 0; i < param::count; ++i)
    if (given_[at(i)] != left_with_[at(i)]) give(i, given_[at(i)]);
  with_piano([&](auto& piano) {
    const auto hear = [&](std::span<const TimedMidi> messages) noexcept BDSM_NONBLOCKING {
      piano.process(messages.data(), static_cast<int>(messages.size()), nullptr, nullptr, 0);
    };
    hear(change_.pedals());
    hear(change_.messages());
    if (change_.lost()) {  // a release or a pedal that came up may be among them
      const int channel = std::countr_zero(piano.spec().control.channel_mask) & 15;
      const std::array<TimedMidi, 2> let_all_go{controller(channel, midi_cc::kAllNotesOff, 0),
                                                controller(channel, midi_cc::kResetAllControllers, 0)};
      hear(let_all_go);
    }
  });
  change_.forget();
}

/// Only while nothing else is to happen on the way. A parameter that has changed since the last tick may have
/// something to tell the microphones' filters at the next one; and while another piano is to come, the
/// messages may be for that one. Otherwise it goes as far as only messages come, and if that is too far, to a
/// tick: there the sub-blocks end too.
void GrandPiano::play_at_once() noexcept BDSM_NONBLOCKING {
  FullGrand& piano = *piano_.full;
  if (piano.ahead() > 0 || turned_ || change_.waits()) return;
  const auto past = static_cast<int>(sample_time() % static_cast<std::uint64_t>(kControlPeriod));
  const int way = only_messages_for(FullGrand::kFarthest - past);
  messages_within(way, [&piano](const MidiMessage& m, int offset) noexcept BDSM_NONBLOCKING {
    piano.send_ahead(for_the_piano(m), offset);
  });
  piano.play_ahead(way);
}

/// The piano writes its parts into stems_ and nothing to the outputs; the last sum is mix()'s. Where there is
/// no piano the parts are silent, and only the levels and the sidechain go on.
void GrandPiano::render(const float* in_l, const float* in_r, float* out_l, float* out_r,
                        int n) noexcept BDSM_NONBLOCKING {
  fresh_ = false;
  if (change_.gone()) return mix(in_l, in_r, out_l, out_r, n);
  PianoTelemetry record;
  for (std::size_t j = 0; j < 2; ++j) {
    record.board[j] = stems_.board[j].data();
    record.fdn[j] = stems_.high_band[j].data();
    record.case_noise[j] = stems_.knocks[j].data();
  }
  // The block's own numbers of threads, one if an executor refused the block. (Without an executor the piano
  // refuses the number, and steps on this thread as it would anyway.)
  with_piano([&](auto& piano) { (void)piano.set_job_participants(block_participants()); });
  if (piano_.full != nullptr) play_at_once();
  if (piano_.live != nullptr) piano_.live->set_board_participants(block_participants_ahead());
  if (mics_ != nullptr) {
    if (new_block_) mics_->begin_block(block_participants_ahead());
    new_block_ = false;
    mics_->before();
  }
  with_piano([&](auto& piano) { piano.process(nullptr, 0, nullptr, nullptr, n, &record); });
  if (mics_ != nullptr) return mix_microphones(in_l, in_r, out_l, out_r, n);
  if (change_.fading()) {
    const std::array<double*, 6> parts{record.board[0], record.board[1],      record.fdn[0],
                                       record.fdn[1],   record.case_noise[0], record.case_noise[1]};
    change_.fade(parts, n);
    change_.pass(n);
  }
  mix(in_l, in_r, out_l, out_r, n);
}

/// The case at its level to the microphones, and behind their desk the gain and the sidechain, as in mix();
/// then the outputs that have the microphones by themselves, as many as the host wants. Where the old piano
/// fades, it does so behind each desk: a desk may hold a microphone back, and what it still holds would else
/// be cut off when the fade is over.
void GrandPiano::mix_microphones(const float* in_l, const float* in_r, float* out_l, float* out_r,
                                 int n) noexcept BDSM_NONBLOCKING {
  const bool side = in_l != nullptr && in_r != nullptr && (monitor_.now != 0.0 || monitor_.target != 0.0);
  const auto count = static_cast<std::size_t>(n);
  for (std::size_t i = 0; i < count; ++i) {
    const double c = knocks_.step(smooth_);
    stems_.knocks[0][i] *= c, stems_.knocks[1][i] *= c;
  }
  const std::array<const double*, 2> knocks{stems_.knocks[0].data(), stems_.knocks[1].data()};
  // The board's own two microphones are not heard: their rows take the desk's two channels.
  double* const left = stems_.board[0].data();
  double* const right = stems_.board[1].data();
  const std::array<double*, 2> sides{left, right};
  const bool fades = change_.fading();
  mics_->mix(knocks.data(), left, right, n);
  if (fades) change_.fade(sides, n);  // the filters' three seconds, too
  for (std::size_t i = 0; i < count; ++i) {
    const double g = gain_.step(smooth_);
    const double m = monitor_.step(smooth_);
    (void)high_band_.step(smooth_);  // this board has none; the level goes on as anywhere
    const double full = full_scale_ * g;
    double l = full * left[i], r = full * right[i];
    if (side) {
      l = fmadd(g * m, static_cast<double>(in_l[i]), l);
      r = fmadd(g * m, static_cast<double>(in_r[i]), r);
    }
    out_l[i] = static_cast<float>(l);
    out_r[i] = static_cast<float>(r);
  }
  static_assert(GrandMicrophones::kOwn <= kMostFurther);
  for (int j = 0; j < GrandMicrophones::kOwn; ++j) {
    const std::array<float*, 2> to{further(j, 0), further(j, 1)};
    if (to[0] == nullptr && to[1] == nullptr) continue;
    mics_->own(j, left, right, n);
    if (fades) change_.fade(sides, n);
    for (std::size_t s = 0; s < 2; ++s)
      if (to[s] != nullptr)
        for (std::size_t i = 0; i < count; ++i) to[s][i] = static_cast<float>(full_scale_ * sides[s][i]);
  }
  if (fades) change_.pass(n);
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
