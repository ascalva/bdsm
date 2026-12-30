// -- Engine / FullGrand: building the piano on the full soundboard, and what goes through its ring ----------
// OBJECT:    full_grand.hpp's functions: the board and the piano made from their tables (init); a stretch of
//            samples (process); the player's numbers on their way to the thread that begins a block (tell,
//            change); and who listens (lend).
// INVARIANT: that header's. A change is taken apart and put together again in one order, so what the control
//            layer gets is what a player has set, number by number.
// ENFORCED:  test: test_full_grand.cpp, as that header says.
// SEE:       full_grand.hpp (the model); full_player.hpp (the ring, the blocks, and when the sound is there);
//            loop_sources.hpp (which board fits which piano, and when one may fall asleep).

#include "bdsm/engine/full_grand.hpp"

#include <bit>
#include <cstddef>
#include <limits>
#include <new>

#include "bdsm/assemblies/loop_sources.hpp"
#include "bdsm/control/midi.hpp"
#include "bdsm/junctions/loop_string.hpp"
#include "bdsm/junctions/loop_strings.hpp"
#include "bdsm/output/mic_plan.hpp"
#include "bdsm/resonators/pair_state.hpp"
#include "bdsm/tables/mode_table.hpp"

namespace bdsm::engine {

namespace {

/// What no number is equal to, itself included.
constexpr double kNothingYet = std::numeric_limits<double>::quiet_NaN();

}  // namespace

// ===========================================================================================================
// Off the audio thread
// ===========================================================================================================

/// The quick looks first: a folder may hold the tables of several soundboards, each for several rates.
const char* FullGrand::misfit(std::span<const std::byte> full, std::span<const std::byte> live,
                              double rate_hz) noexcept {
  ModeTable whole, small;
  if (whole.open(full) != Status::ok) return "the file";
  if (!LoopTable::is_loop(whole)) return "block.samples";
  const TableArray rate = whole.find("block.rate_hz");
  if (!rate.is(1, 1) || rate.number(0) != rate_hz) return "block.rate_hz";
  const TableArray all = whole.find("mode.freq_hz");
  if (small.open(live) != Status::ok) return "mode.freq_hz";
  const TableArray first = small.find("mode.freq_hz");
  if (first.rows == 0 || !first.is(first.rows, 1) || first.rows > all.rows || !all.is(all.rows, 1))
    return "mode.freq_hz";
  for (std::size_t n = 0; n < first.rows; ++n)
    if (first.number(n) != all.number(n)) return "mode.freq_hz";
  LoopTable table;
  return table.open(whole) == Status::ok ? nullptr : table.invalid_field();
}

/// A row for each direction of each string's end.
bool FullGrand::brings_metal(std::span<const std::byte> full) noexcept {
  ModeTable table;
  if (table.open(full) != Status::ok || !LoopTable::is_loop(table)) return false;
  const std::size_t strings = table.find("string.note").rows;
  return strings > 0 && table.find("row.point").rows == at(kLoopAxes) * strings;
}

/// Key by key: both tables list the strings from the bass on, but nobody has promised that.
bool FullGrand::same_strings(const LoopTable& table, const LiveBoard& small) noexcept {
  if (table.counts().strings != small.strings()) return false;
  for (int key = 0; key < PianoSpec::kKeys; ++key) {
    const int note = PianoSpec::kLowestNote + key, count = table.strings_of(note);
    if (count != small.strings_of_key(key)) return false;
    for (int i = 0; i < count; ++i)
      if (table.string_of(note, i) != small.string_of(note, i)) return false;
  }
  return true;
}

/// The board first, then the piano on it, which makes the loops between the two.
Status FullGrand::init(const PianoSpec& spec, const PianoStringTable& strings, const LoopTable& table,
                       const LiveBoard& small, int threads) noexcept {
  ready_ = false;
  if (!LoopSources::fits(spec, table) || !same_strings(table, small) || small.mics() < 1)
    return Status::invalid_argument;
  // 1. The board.
  spec_ = spec;
  board_memory_.reset(new (std::nothrow) HeapArena(Board::required_bytes(table)));
  if (board_memory_ == nullptr) return Status::out_of_memory;
  if (const Status s = board_.init(*board_memory_, table); s != Status::ok) return s;
  // 2. What the piano is made from. The case is heard where the small board's own microphones stand, so its
  //    knocks reach the movable ones by the same way as there (grand_microphones.hpp, "The case"). A player
  //    has no time for many knocks at once, and a render is to have the same bits: so the case always has the
  //    room that it needs for playing.
  std::array<VirtualMicSpec, CaseAhead::kChannels> places;
  for (int j = 0; j < CaseAhead::kChannels; ++j) {
    const double* const place = small.mic_place_m(std::min(j, small.mics() - 1));
    places[at(j)] = {place[0], place[1], place[2]};
  }
  ears_.lend(nullptr);
  ears_.set_tick(output::MicPlan::tick_at(spec_.fs));
  FullPlayerPlan plan;
  plan.piano.piano = &spec_, plan.piano.table = &strings;
  plan.piano.mics = places, plan.piano.case_spare = CaseAhead::kUsualSpare;
  plan.piano.along = plan.piano.metal = has_metal();
  plan.piano.silent_j = LoopSources::silent_energy(spec_, table, spec_.output_gain);
  most_ = std::clamp(threads, 1, kMostThreads);
  plan.max_participants = most_;
  plan.owner = this, plan.changed = &FullGrand::changed;
  // 3. The piano.
  if (const Status s = player_.init(plan, board_, ears_); s != Status::ok) return s;
  // The filters are far enough ahead (the overview, "No delay"), or nobody would know of the delay.
  if (player_.delay() != 0) return Status::invalid_argument;
  touch_ = taken_touch_ = spec_.control.params;
  pedal_ = taken_pedal_ = LiftCurve{};
  told_.fill(kNothingYet);
  bound_ = behind_ = false, participants_ = 1, ahead_ = 0, linger_s_ = 0.0;
  ready_ = true;
  return Status::ok;
}

/// The ears say of themselves what they are made for; what LentEars says of their tick has to be true.
Status FullGrand::lend(MicsInLoop* ears) noexcept {
  ears_.lend(nullptr);
  if (ears == nullptr) return Status::ok;
  if (!ears->fits(board_.rows())) return Status::invalid_argument;
  for (int b = 0; b < 8; ++b)
    if (ears->heard_after(b) != ears_.heard_after(b)) return Status::invalid_argument;
  ears_.lend(ears);
  return Status::ok;
}

/// The board's here, the rest by the player.
void FullGrand::keep(rt::MemoryKeeper* keeper) noexcept {
  if (board_memory_ != nullptr) (void)board_memory_->keep(keeper);
  player_.keep(keeper);
}

// ===========================================================================================================
// The audio thread
// ===========================================================================================================

/// The changes first, which would be forgotten with the messages.
void FullGrand::reset() noexcept BDSM_NONBLOCKING {
  if (!ready_) return;
  finish();
  take_back([](const TimedMidi& /*message*/) noexcept BDSM_NONBLOCKING {});
  player_.reset();
  behind_ = false, ahead_ = 0;
}

/// The blocks that are full now begin, and their sound is there when it returns.
void FullGrand::play_ahead(int samples) noexcept BDSM_NONBLOCKING {
  if (!ready_ || ahead_ > 0) return;
  if (behind_) make_up();
  (void)player_.linger_for(linger_s_);  // costs nothing if it is as it was
  ahead_ = std::clamp(samples, 0, kFarthest);
  player_.play(ahead_, participants_);
}

/// The messages into the ring; then, if there are samples, their blocks, and what the case brings in them.
/// The board's sound is the ears' to give. In the middle of a way that has been played at once only the case
/// is left to do.
void FullGrand::process(const TimedMidi* messages, int count, std::nullptr_t /*left*/,
                        std::nullptr_t /*right*/, int n,
                        const PianoTelemetry* record) noexcept BDSM_NONBLOCKING {
  if (!ready_) return;
  if (ahead_ == 0) {
    for (int i = 0; i < count; ++i) send(messages[i]);
    if (n > 0) play_ahead(n);
  }
  if (n <= 0) return;
  ahead_ -= std::min(n, ahead_);
  if (record == nullptr) return;
  for (int j = 0; j < CaseAhead::kChannels; ++j) {
    if (record->case_noise[j] != nullptr) player_.knocks().sound(j, heard() - n, n, record->case_noise[j]);
    for (double* const none : {record->board[j], record->fdn[j]})
      if (none != nullptr) std::fill_n(none, n, 0.0);
  }
}

/// Declared in the header.
bool FullGrand::set_control_params(const ControlParams& params) noexcept BDSM_NONBLOCKING {
  touch_ = params;
  const std::array<double, kBite> numbers{
      params.touch.gamma,     params.touch.v_min_mps,
      params.touch.v_max_mps, params.release.fast_s,
      params.release.slow_s,  params.sostenuto_mode == SostenutoMode::keys_down ? 1.0 : 0.0};
  return tell(numbers, kGamma, kTakeTouch);
}

/// Declared in the header.
bool FullGrand::set_half_pedal(const LiftCurve& curve) noexcept BDSM_NONBLOCKING {
  pedal_ = curve;
  const std::array<double, kNumbers - kBite> numbers{curve.bite, curve.width};
  return tell(numbers, kBite, kTakePedal);
}

/// A string that sleeps has nothing to show, though its partials have a speed as seen from its end, which
/// moves on with the bridge (loop_string.hpp, "Sleep"). While a hammer is near, the motion is with the key.
int FullGrand::partial_energies(int key, std::span<double> to) const noexcept BDSM_NONBLOCKING {
  std::fill(to.begin(), to.end(), 0.0);
  const LoopStrings& strings = player_.piano().strings();
  const int k = player_.piano().key_of(PianoSpec::kLowestNote + key);
  if (k < 0) return 0;
  std::array<double, at(pair_state_size(LoopString::kMostPartials))> state;  // 8 KB of the caller's stack
  int most = 0;
  for (int i = 0; i < strings.strings_of(k); ++i) {
    const int s = strings.first_string(k) + i;
    const LoopString& string = strings.string(s);
    const int partials = std::min(string.partials(), static_cast<int>(to.size()));
    most = std::max(most, partials);
    if (!strings.struck(k) && string.asleep()) continue;
    strings.free_state(s, state.data());
    const std::span<const double> mass = string.body().source().mass;
    for (int n = 0; n < partials; ++n)
      for (int d = 0; d < kPairDirections; ++d) {
        const double q = state[at(pair_place(n) + d)], v = state[at(pair_speed(n) + d)];
        to[at(n)] += 0.5 * (mass[at(n)] * v * v + string.body().stiffness(n) * q * q);
      }
  }
  return most;
}

/// Nothing goes into the ring if nothing is new: a host repeats itself, and a new curve moves a pedal's glide
/// by a rounding even if it is the old one.
bool FullGrand::tell(std::span<const double> numbers, int first, int take) noexcept BDSM_NONBLOCKING {
  bool any = false;
  for (std::size_t i = 0; i < numbers.size(); ++i) {
    double& told = told_[at(first) + i];
    if (told == numbers[i]) continue;
    if (!say(first + static_cast<int>(i), numbers[i])) return false;
    told = numbers[i], any = true;
  }
  return !any || say(take, 0.0);
}

/// Whatever finds no room this time either comes with the next call.
void FullGrand::make_up() noexcept BDSM_NONBLOCKING {
  behind_ = false;
  told_.fill(kNothingYet);
  (void)set_control_params(touch_);
  (void)set_half_pedal(pedal_);
  const int channel = std::countr_zero(spec_.control.channel_mask) & 15;
  for (const std::uint8_t number : {midi_cc::kAllNotesOff, midi_cc::kResetAllControllers}) {
    TimedMidi m;
    m.size = 3;
    m.bytes[0] = static_cast<std::uint8_t>(0xB0 | channel), m.bytes[1] = number;
    send(m);
  }
}

// ===========================================================================================================
// Whoever begins a block
// ===========================================================================================================

/// Between two messages, while nobody else is at work: the control layer may be written to.
void FullGrand::change(int what, double value) noexcept BDSM_NONBLOCKING {
  ControlLayer& control = player_.piano().control();
  switch (what) {
    case kGamma:
      taken_touch_.touch.gamma = value;
      return;
    case kSpeedMin:
      taken_touch_.touch.v_min_mps = value;
      return;
    case kSpeedMax:
      taken_touch_.touch.v_max_mps = value;
      return;
    case kReleaseFast:
      taken_touch_.release.fast_s = value;
      return;
    case kReleaseSlow:
      taken_touch_.release.slow_s = value;
      return;
    case kSostenuto:
      taken_touch_.sostenuto_mode = value != 0.0 ? SostenutoMode::keys_down : SostenutoMode::mechanical;
      return;
    case kBite:
      taken_pedal_.bite = value;
      return;
    case kWidth:
      taken_pedal_.width = value;
      return;
    case kTakeTouch:
      (void)control.set_params(taken_touch_);
      return;
    case kTakePedal:
      for (int i = 0; i < spec_.control.num_pedals; ++i)
        if (const PedalSpec& pedal = spec_.control.pedals[i]; pedal.role == PedalRole::lift)
          (void)control.set_pedal_curve(i, taken_pedal_, pedal.smoothing_s);
      return;
    default:
      ears_.change(what - kEars, value);
  }
}

}  // namespace bdsm::engine
