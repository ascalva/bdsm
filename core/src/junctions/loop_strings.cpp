// -- Junctions / LoopStrings: the lists of a block, and the making of all strings ---------------------------
// OBJECT:    the bodies of LoopStrings: its arrays, which strings and which struck keys stand on which
//            lists and in which unit, what a unit does with them, and in which block a string changes its
//            partials when a pedal moves.
// INVARIANT: that of loop_strings.hpp. A unit writes its strings' motions and their lines of r or dr, a
//            struck key's also whether its hammer is still near, and nothing else; what units share they
//            only read.
// ENFORCED:  test: test_loop_strings.cpp, test_loop_key.cpp.
// SEE:       loop_strings.hpp (the overview: read it first); loop_string.cpp (what one string does);
//            loop_key.cpp (what a struck key does).

#include "bdsm/junctions/loop_strings.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <numeric>
#include <span>

namespace bdsm {

namespace {

/// An index, as the containers want it.
constexpr std::size_t at(int i) noexcept { return static_cast<std::size_t>(i); }

/// Rows of 32 numbers begin on cache lines of their own.
constexpr std::size_t kRowAlign = Arena::kMaxAlign;

/// The block out of `blocks` in which `share` (0 to 1) of a work is reached, if every block does `ratio`
/// times what the one before it did.
int block_of(double share, int blocks, double ratio) noexcept {
  double all = 0.0, one = 1.0;
  for (int i = 0; i < blocks; ++i, one *= ratio) all += one;
  double done = 0.0;
  one = 1.0;
  for (int i = 0; i < blocks; ++i, one *= ratio) {
    done += one / all;
    if (share < done) return i;
  }
  return blocks - 1;
}

}  // namespace

/// Declared in the header.
constinit const LoudKey LoopStrings::kNoStretch;

// ===========================================================================================================
// Plan time
// ===========================================================================================================

/// Declared in the header.
bool LoopStrings::fits(std::span<const LoopKeySource> keys, int axes) noexcept {
  if (axes < kPairDirections || axes > kLoopAxes) return false;
  for (const LoopKeySource& key : keys) {
    if (key.unisons < 1 || key.unisons > kLoopUnison) return false;
    const bool damped = key.string[0].damper > 0.0;
    for (int i = 0; i < key.unisons; ++i) {
      const LoopStringSource& s = key.string[at(i)];
      if (s.direction[0] == nullptr || s.direction[1] == nullptr || (s.damper > 0.0) != damped) return false;
      if (LoopString::required_bytes(s.direction[0]->bank().modes(), key.steps, damped) == 0) return false;
      if (s.along == nullptr) continue;
      if (axes < kLoopAxes || LoopString::required_bytes(s.along->bank().modes(), 1, false) == 0)
        return false;
    }
    if (key.hammer.port >= 0 && LoopKey::required_bytes(key) == 0) return false;
    if (LoudKey::wanted(key) && (axes < kLoopAxes || LoudKey::required_bytes(key) == 0)) return false;
  }
  return !keys.empty();
}

/// Declared in the header.
std::size_t LoopStrings::required_bytes(std::span<const LoopKeySource> keys, int axes) noexcept {
  if (!fits(keys, axes)) return 0;
  std::size_t strings = 0, rods = 0, stretched = 0, bytes = 0;
  for (const LoopKeySource& key : keys) {
    for (int i = 0; i < key.unisons; ++i, ++strings) {
      const LoopStringSource& s = key.string[at(i)];
      bytes += LoopString::required_bytes(s.direction[0]->bank().modes(), key.steps, s.damper > 0.0);
      if (s.along != nullptr) bytes += LoopString::required_bytes(s.along->bank().modes(), 1, false), ++rods;
    }
    bytes += LoopKey::required_bytes(key);  // 0 for a key without a hammer
    bytes += LoudKey::required_bytes(key);  // and for one that is never stretched
    if (LoudKey::wanted(key)) stretched = keys.size();
  }
  const std::size_t rows = strings * at(axes);
  return bytes + Arena::bytes_for<String>(strings) + Arena::bytes_for<Rod>(rods) +
         Arena::bytes_for<Hammer>(keys.size()) + Arena::bytes_for<Key>(keys.size()) +
         Arena::bytes_for<LoopKey::Throw>(keys.size() * at(LoopKey::kMostThrows)) +
         Arena::bytes_for<Loud>(stretched) + Arena::bytes_for<double, kRowAlign>(strings) +
         Arena::bytes_for<double>(strings) + Arena::bytes_for<bool>(keys.size()) +
         3 * Arena::bytes_for<int>(strings) + 4 * Arena::bytes_for<int>(keys.size()) +
         Arena::bytes_for<int>(at(kMostUnits) + 1) + Arena::bytes_for<int>(rows) +
         (stretched > 0 ? 3 : 2) * Arena::bytes_for<double, kRowAlign>(rows * at(kLoopBlock));
}

/// Declared in the header: the room for one string after the other is the longest one's.
std::size_t LoopStrings::scratch(std::span<const LoopKeySource> keys) noexcept {
  std::size_t most = 0;
  if (fits(keys, kLoopAxes))
    for (const LoopKeySource& key : keys)
      for (int i = 0; i < key.unisons; ++i)
        most = std::max(most, LoopString::scratch(key.string[at(i)].direction[0]->bank().modes()));
  return most;
}

/// Declared in the header.
Status LoopStrings::init(Arena& arena, std::span<const LoopKeySource> keys, int axes) noexcept {
  string_ = {};
  rod_ = {};
  key_ = {};
  if (!fits(keys, axes)) return Status::invalid_argument;
  std::size_t strings = 0, rods = 0, stretched = 0;
  for (const LoopKeySource& key : keys) {
    if (LoudKey::wanted(key)) stretched = keys.size();
    strings += at(key.unisons);
    for (int i = 0; i < key.unisons; ++i) rods += key.string[at(i)].along != nullptr ? 1 : 0;
  }
  const std::size_t rows = strings * at(axes);
  const std::span<String> string = arena.alloc<String>(strings);
  const std::span<Rod> rod = arena.alloc<Rod>(rods);
  hammer_ = arena.alloc<Hammer>(keys.size());
  loud_ = arena.alloc<Loud>(stretched);
  level_ = arena.alloc<double, kRowAlign>(strings);
  work_ = arena.alloc<double>(strings);
  const std::span<Key> key = arena.alloc<Key>(keys.size());
  throw_ = arena.alloc<LoopKey::Throw>(keys.size() * at(LoopKey::kMostThrows));
  near_ = arena.alloc<bool>(keys.size());
  key_of_ = arena.alloc<int>(strings);
  rod_of_ = arena.alloc<int>(strings);
  listed_string_ = arena.alloc<int>(strings);
  listed_key_ = arena.alloc<int>(keys.size());
  loud_key_ = arena.alloc<int>(keys.size());
  struck_key_ = arena.alloc<int>(keys.size());
  asked_key_ = arena.alloc<int>(keys.size());
  unit_ = arena.alloc<int>(at(kMostUnits) + 1);
  irregular_row_ = arena.alloc<int>(rows);
  r_ = arena.alloc<double, kRowAlign>(rows * at(kLoopBlock));
  dr_ = arena.alloc<double, kRowAlign>(rows * at(kLoopBlock));
  reckoned_ = arena.alloc<double, kRowAlign>(stretched > 0 ? rows * at(kLoopBlock) : 0);
  if (arena.failed()) return Status::out_of_memory;
  int s = 0, r = 0;
  for (std::size_t k = 0; k < keys.size(); ++k) {
    key[k] = {.first = s, .strings = keys[k].unisons, .damped = keys[k].string[0].damper > 0.0};
    for (int i = 0; i < keys[k].unisons; ++i, ++s) {
      const LoopStringSource& from = keys[k].string[at(i)];
      key_of_[at(s)] = static_cast<int>(k);
      if (const Status status = string[at(s)].string.init(arena, from.direction[0]->bank().modes(),
                                                          keys[k].steps, from.damper > 0.0);
          status != Status::ok)
        return status;
      rod_of_[at(s)] = kNoRod;
      if (from.along == nullptr) continue;
      // Along itself: a sample is one step, whatever the key's hammer needs, and nothing damps it.
      rod_of_[at(s)] = r;
      Rod& own = rod[at(r++)];
      if (const Status status = own.string.init(arena, from.along->bank().modes(), 1, false);
          status != Status::ok)
        return status;
      own.row = LoopRows{static_cast<int>(strings), axes}.row(s, kPairDirections);
    }
    if (LoudKey::wanted(keys[k]))
      if (const Status status = loud_[k].key.init(arena, keys[k]); status != Status::ok) return status;
    if (keys[k].hammer.port < 0) continue;
    if (const Status status = hammer_[k].key.init(arena, keys[k]); status != Status::ok) return status;
  }
  string_ = string;
  rod_ = rod;
  key_ = key;
  axes_ = axes;
  return Status::ok;
}

/// Declared in the header.
Status LoopStrings::build(std::span<const LoopKeySource> keys, double sample_s,
                          std::span<la::Dd> scratch) noexcept {
  if (keys.empty() || keys.size() != key_.size() || !fits(keys, axes_)) return Status::invalid_argument;
  std::fill(work_.begin(), work_.end(), 0.0);
  for (std::size_t k = 0; k < keys.size(); ++k) {
    Key& key = key_[k];
    LoopKey& hammer = hammer_[k].key;
    if (keys[k].unisons != key.strings || (keys[k].string[0].damper > 0.0) != key.damped ||
        (keys[k].hammer.port >= 0) != (hammer.rows() > 0) ||
        LoudKey::wanted(keys[k]) != (stretch(static_cast<int>(k)).strings() > 0))
      return Status::invalid_argument;
    std::array<LoopString*, kLoopUnison> strings{};
    for (int i = 0; i < key.strings; ++i) {
      const LoopStringSource& from = keys[k].string[at(i)];
      LoopString& string = string_[at(key.first + i)].string;
      if (const Status s =
              string.build(*from.direction[0], *from.direction[1], sample_s, from.damper, scratch);
          s != Status::ok)
        return s;
      strings[at(i)] = &string;
      const int rod = rod_of_[at(key.first + i)];
      if ((from.along != nullptr) != (rod != kNoRod)) return Status::invalid_argument;
      if (rod == kNoRod) continue;
      if (const Status s = rod_[at(rod)].string.build(*from.along, *from.along, sample_s, 0.0, scratch);
          s != Status::ok)
        return s;
    }
    key.share = key.then = key.damped ? 1.0 : 0.0;
    std::array<int, kLoopKeyRows> key_rows{};
    key.rows = rows_of(static_cast<int>(k), key_rows.data());
    if (hammer.rows() > 0) {
      std::array<int, LoopKey::kRows> across{};
      std::copy_n(key_rows.begin(), across.size(), across.begin());
      if (const Status s = hammer.build(keys[k], strings, across, sample_s); s != Status::ok) return s;
    }
    if (!LoudKey::wanted(keys[k])) continue;
    LoudKey::Strings both{.across = strings};
    for (int i = 0; i < key.strings; ++i)
      if (const int rod = rod_of_[at(key.first + i)]; rod != kNoRod)
        both.along[at(i)] = &rod_[at(rod)].string;
    // A single rod is that of all strings.
    LoopString* one = nullptr;
    for (LoopString* rod : both.along) one = one == nullptr ? rod : one;
    for (int i = 0; i < key.strings; ++i)
      if (both.along[at(i)] == nullptr) both.along[at(i)] = one;
    if (const Status s =
            loud_[k].key.build(keys[k], both, hammer.rows() > 0 ? &hammer : nullptr, key_rows, sample_s);
        s != Status::ok)
      return s;
    for (int i = 0; i < key.strings; ++i) work_[at(key.first + i)] = loud_[k].key.string(i).work();
  }
  turns();
  cut();
  loop_ = told_loop_ = LoopDampers::down;
  clear();
  return Status::ok;
}

/// Declared in the header. A string changes its partials in a time that goes with the square of their
/// number. While the change of all strings is under way, those that go by small steps cost more than
/// those that go by their own partials. So blocks take equally long if on the way back each block has
/// less of the changes than the one before, for more and more strings step through; and on the way over
/// each has more. The two ratios come from the times that all strings of the piano took in the study for
/// ADR-0021: 28 us a sample for all changes back, 36 for all changes over, and 7.7 for what small steps
/// cost more.
void LoopStrings::turns() noexcept {
  constexpr double kFewer = 0.79;  // 28 / (28 + 7.7)
  constexpr double kMore = 1.27;   // 1 + 7.7 / (36 - 7.7)
  const auto work = [this](int s) {
    const double partials = string(s).partials();
    return string(s).damped() ? partials * partials : 0.0;
  };
  double all = 0.0;
  for (int s = 0; s < strings(); ++s) all += work(s);
  if (!(all > 0.0)) return;
  // Neighbours in this order stand far from each other on the bridge: so each unit of `finish` gets some
  // of the changes in every block, and no unit many. The stride only has to have no divisor in common
  // with S.
  int stride = 97;
  while (std::gcd(stride, strings()) != 1) ++stride;
  double done = 0.0;
  for (int i = 0; i < strings(); ++i) {
    const int s = static_cast<int>(static_cast<long long>(i) * stride % strings());
    const double share = (done + 0.5 * work(s)) / all;  // of the changes, up to the middle of this string's
    string_[at(s)].string.set_turns(block_of(share, LoopString::kSpread, kMore),
                                    block_of(share, kWayBack, kFewer));
    done += work(s);
  }
}

/// Declared in the header. The long strings of the bass come first in the list, so no thread finds one of
/// them at its end, when the others have nothing left to do.
void LoopStrings::cut() noexcept {
  const auto partials_of = [this](const Key& key) {
    int n = 0;
    for (int s = key.first; s < key.first + key.strings; ++s)
      n += string(s).partials() + (along(s) != nullptr ? along(s)->partials() : 0);
    return n;
  };
  int all = 0;
  for (const Key& key : key_) all += partials_of(key);
  units_ = 0;
  unit_[0] = 0;
  for (int k = 0, partials = 0; k < keys(); ++k) {
    partials += partials_of(key_[at(k)]);
    if (partials * kMostUnits < all && k + 1 < keys()) continue;
    unit_[at(++units_)] = k + 1;
    partials = 0;
  }
}

/// Declared in the header.
void LoopStrings::answers(LoopDampers which, double* out) const noexcept {
  for (int s = 0; s < strings(); ++s)
    for (int d = 0; d < kPairDirections; ++d) string(s).answers(which, out + kLoopBlock * rows().row(s, d));
  std::fill(out + kLoopBlock * at(strings() * kPairDirections), out + rows().numbers(), 0.0);
  for (const Rod& x : rod_) x.string.answers(which, out + kLoopBlock * x.row);
}

/// Declared in the header.
int LoopStrings::rows_across(int key, int* out) const noexcept BDSM_NONBLOCKING {
  const Key& of = key_[at(key)];
  int n = 0;
  for (int i = 0; i < of.strings; ++i)
    for (int d = 0; d < kPairDirections; ++d) out[n++] = rows().row(of.first + i, d);
  return n;
}

/// Declared in the header.
int LoopStrings::rows_of(int key, int* out) const noexcept {
  const Key& of = key_[at(key)];
  int n = rows_across(key, out);
  for (int i = 0; i < of.strings && stretch(key).strings() > 0; ++i)
    if (rod_of_[at(of.first + i)] != kNoRod) out[n++] = rows().row(of.first + i, kPairDirections);
  return n;
}

/// Declared in the header.
void LoopStrings::set_local(int key, LoopDampers which, const double* answers) noexcept {
  // The stretch gives the hammer its part.
  if (stretch(key).strings() > 0) return loud_[at(key)].key.set_local(which, answers);
  if (LoopKey& hammer = hammer_[at(key)].key; hammer.rows() > 0) hammer.set_local(which, answers);
}

// ===========================================================================================================
// Events
// ===========================================================================================================

/// Declared in the header.
void LoopStrings::expect_dampers(Lift lift) noexcept BDSM_NONBLOCKING {
  lift_ = lift;
  warned_ = lift == Lift::soon ? std::min(warned_ + 1, kWayBack) : 0;
}

/// Declared in the header.
bool LoopStrings::strike(int key, int sample, double speed, bool una_corda) noexcept BDSM_NONBLOCKING {
  Key& of = key_[at(key)];
  LoopKey::Throw* const blow = &throw_[at(key * LoopKey::kMostThrows)];
  if (hammer(key).rows() == 0 || of.throws == LoopKey::kMostThrows || sample < 0 || sample >= kLoopBlock ||
      !(speed > 0.0) || !std::isfinite(speed) || (of.throws > 0 && sample < blow[of.throws - 1].sample))
    return false;
  blow[of.throws++] = {.sample = sample, .speed = speed, .una_corda = una_corda};
  of.then = 0.0;
  return true;
}

/// Declared in the header.
LoopDampers LoopStrings::choose_loop() const noexcept BDSM_NONBLOCKING {
  for (std::size_t k = 0; k < key_.size(); ++k) {
    const Key& key = key_[k];
    if (key.damped && key.share == 1.0 && key.throws == 0 && !near_[k]) return LoopDampers::down;
  }
  return LoopDampers::up;
}

/// Declared in the header.
bool LoopStrings::asked(const Key& key) const noexcept BDSM_NONBLOCKING {
  if (asks_ != Asks::all || !key.damped) return false;
  return loop_ == LoopDampers::up ? key.share > 0.0 : key.share != 1.0;
}

/// Declared in the header.
void LoopStrings::clear() noexcept BDSM_NONBLOCKING {
  for (String& s : string_) s.string.clear();
  // Nobody asks these what they pull in the next block, as begin_pulls() does with the others. It is nothing.
  for (Rod& x : rod_) {
    x.string.clear();
    std::fill_n(lines(r_, x)[0], kLoopBlock, 0.0);
  }
  for (Loud& x : loud_) x.key.clear();
  std::fill(level_.begin(), level_.end(), 0.0);
  floor_ = cap_ = 0.0;
  for (std::size_t k = 0; k < key_.size(); ++k) {
    if (hammer_[k].key.rows() > 0) hammer_[k].key.clear();
    near_[k] = key_[k].in = false;
    key_[k].throws = 0;
    key_[k].share = key_[k].then;
    key_[k].told = kNever;
  }
  lift_ = Lift::none;
  outlook_ = {};
  warned_ = irregular_ = calm_irregular_ = listed_ = listed_keys_ = loud_keys_ = 0;
  struck_ = asked_keys_ = blocks_ = 0;
  several_ = false;
}

/// Declared in the header.
void LoopStrings::set_state(int s, const double* state, const std::array<double, kPairDirections>& place,
                            const std::array<double, kPairDirections>& speed) noexcept BDSM_NONBLOCKING {
  string_[at(s)].string.set_state(state, place, speed);
  const int k = key_of_[at(s)];
  key_[at(k)].told = kNever;
  if (stretch(k).strings() == 0) return;
  LoudKey& loud = loud_[at(k)].key;
  const int i = s - key_[at(k)].first;
  loud.forget(i, r_.data());
  loud.look(i, floor_);
  level_[at(s)] = loud.level(i);
}

// ===========================================================================================================
// The lists
// ===========================================================================================================

/// Declared in the header.
int LoopStrings::begin(LoopPhase phase) noexcept BDSM_NONBLOCKING {
  if (phase == LoopPhase::pulls) return begin_pulls();
  if (phase == LoopPhase::finish) return begin_finish();
  return asked_keys_ + (calm_irregular_ + kRowsAUnit - 1) / kRowsAUnit;
}

/// Declared in the header.
int LoopStrings::begin_pulls() noexcept BDSM_NONBLOCKING {
  listed_ = listed_keys_ = loud_keys_ = struck_ = asked_keys_ = irregular_ = 0;
  const bool other_loop = loop_ != told_loop_;
  told_loop_ = loop_;
  for (int k = 0; k < keys(); ++k) {
    Key& key = key_[at(k)];
    key.in = near_[at(k)] || key.throws > 0;
    if (key.in) {
      struck_key_[at(struck_++)] = k;
      continue;
    }
    // 1. Whose word does not hold any more. The strings are only looked at if something has changed for
    //    their key, for they lie in other threads' caches. A key with loud strings sees to that by itself.
    if (is_loud(key)) {
      loud_key_[at(loud_keys_++)] = k;
      key.told = key.share;
    } else if (other_loop || key.share != key.told) {
      key.told = key.share;
      for (int s = key.first; s < key.first + key.strings; ++s)
        if (!string(s).stands(key.share * string(s).full(), loop_)) listed_string_[at(listed_++)] = s;
    }
    // 2. Who will be asked.
    if (asked(key)) irregular_ += rows_across(k, &irregular_row_[at(irregular_)]);
  }
  calm_irregular_ = irregular_;
  // 3. Struck keys. Whether they are asked ahead of the closing is known when all of them are.
  int stretched = 0;
  for (int i = 0; i < struck_; ++i) stretched += stretch(struck_key_[at(i)]).strings() > 0;
  several_ = stretched > 1;
  for (int i = 0; i < struck_; ++i) {
    const int k = struck_key_[at(i)];
    Key& key = key_[at(k)];
    // It goes in, or its damper presses otherwise than it was told when the block before ended.
    key.anew = !near_[at(k)] || key.share != key.told;
    key.told = key.share;
    if (key.anew || ahead(k)) listed_key_[at(listed_keys_++)] = k;
    if (ahead(k)) continue;
    asked_key_[at(asked_keys_++)] = k;
    irregular_ += rows_of(k, &irregular_row_[at(irregular_)]);
  }
  return listed_keys_ + loud_keys_ + (listed_ + kStringsAUnit - 1) / kStringsAUnit;
}

/// Declared in the header. The units may still be at it when the events of a later block come in. So they
/// go by `told` and `in`, which stand still, and not by `share`. The blows of this block have been
/// struck.
int LoopStrings::begin_finish() noexcept BDSM_NONBLOCKING {
  for (Key& key : key_) {
    key.told = key.share = key.then;
    key.throws = 0;
  }
  floor_ = find_floor();
  outlook_ = {.loop = loop_, .lifting = lift_ != Lift::none, .warned = warned_};
  blocks_ = (blocks_ + 1) % kLooks;
  return struck_ + units_;
}

/// Declared in the header. To know who is in, nobody has to be sorted. The work of the loud strings is added
/// up by how far each is below the loudest, in steps of a 32nd of a doubling: the bits of a positive number,
/// read as a whole one, grow with it, by 2^52 for every doubling. Then the steps are gone down from the top
/// until there is no more room.
double LoopStrings::find_floor() noexcept BDSM_NONBLOCKING {
  constexpr int kStep = 47, kSteps = 160;  // which go down by 15 dB; whoever is lower is in the last one
  double loudest = 0.0;
  for (const double level : level_) loudest = std::fmax(loudest, level);
  cap_ *= 0.99;
  const auto bits = [](double x) noexcept BDSM_NONBLOCKING { return std::bit_cast<std::uint64_t>(x); };
  std::array<double, at(kSteps)> work{};
  double taken = 0.0;
  for (const Key& key : key_)
    for (int s = key.first; s < key.first + key.strings; ++s) {
      if (key.in) {
        taken += work_[at(s)];
      } else if (level_[at(s)] > 0.0) {
        const std::uint64_t below = (bits(loudest) - bits(level_[at(s)])) >> kStep;
        work[std::min<std::size_t>(below, kSteps - 1)] += work_[at(s)];
      }
    }
  for (std::size_t i = 0; i < work.size(); ++i) {
    taken += work[i];
    if (taken <= kMostWork || work[i] == 0.0) continue;
    // Just above the loudest that this step can have.
    cap_ = std::fmax(cap_, std::bit_cast<double>(bits(loudest) - (std::uint64_t{i} << kStep) + 1));
    break;
  }
  return std::fmax(LoudKey::kShare * loudest, cap_);
}

/// Declared in the header. In the list of `deviation` the struck keys come first, among the rows they
/// stand behind the calm ones.
void LoopStrings::rows_of_unit(int unit, int& first, int& count) const noexcept BDSM_NONBLOCKING {
  if (unit >= asked_keys_) {
    first = (unit - asked_keys_) * kRowsAUnit;
    count = std::min(kRowsAUnit, calm_irregular_ - first);
    return;
  }
  first = calm_irregular_;
  for (int i = 0; i < unit; ++i) first += key_[at(asked_key_[at(i)])].rows;
  count = key_[at(asked_key_[at(unit)])].rows;
}

// ===========================================================================================================
// The units
// ===========================================================================================================

/// Declared in the header.
void LoopStrings::run_unit(LoopPhase phase, int unit) noexcept BDSM_NONBLOCKING {
  if (phase == LoopPhase::pulls)
    pulls_unit(unit);
  else if (phase == LoopPhase::deviation)
    deviation_unit(unit);
  else
    finish_unit(unit);
}

/// Declared in the header.
void LoopStrings::pulls_unit(int unit) noexcept BDSM_NONBLOCKING {
  if (unit < listed_keys_) return struck_unit(listed_key_[at(unit)]);
  unit -= listed_keys_;
  if (unit < loud_keys_) return loud_unit(loud_key_[at(unit)]);
  const int first = (unit - loud_keys_) * kStringsAUnit;
  int waiting = -1;
  for (int i = first; i < std::min(first + kStringsAUnit, listed_); ++i) {
    const int s = listed_string_[at(i)];
    LoopString& x = string_[at(s)].string;
    x.change(key_[at(key_of_[at(s)])].told * x.full(), loop_, lift_ != Lift::none);
    waiting = say(waiting, s);
  }
  say_last(waiting);
}

/// Declared in the header.
void LoopStrings::struck_unit(int k) noexcept BDSM_NONBLOCKING {
  const Key& key = key_[at(k)];
  LoopKey& hammer = hammer_[at(k)].key;
  if (key.anew) {
    if (!near_[at(k)] && stretch(k).strings() > 0) loud_[at(k)].key.go_in(r_.data());
    near_[at(k)] ? hammer.open(key.told, r_.data()) : hammer.go_in(key.told, r_.data());
    near_[at(k)] = true;
  }
  if (ahead(k))
    loud_[at(k)].key.ask_ahead(loop_, blows(k), a_, steady_, swinging_, r_.data(), reckoned_.data(),
                               dr_.data());
}

/// Declared in the header. All strings of the key have to have said what they pull before the loud ones ask
/// how the bridge will move.
void LoopStrings::loud_unit(int k) noexcept BDSM_NONBLOCKING {
  const Key& key = key_[at(k)];
  int waiting = -1;
  for (int s = key.first; s < key.first + key.strings; ++s) {
    LoopString& x = string_[at(s)].string;
    const double strength = key.told * x.full();
    if (x.stands(strength, loop_)) continue;
    x.change(strength, loop_, lift_ != Lift::none);
    waiting = say(waiting, s);
  }
  say_last(waiting);
  loud_[at(k)].key.pass(loop_, a_, steady_, swinging_, r_.data());
}

/// Declared in the header.
void LoopStrings::deviation_unit(int unit) noexcept BDSM_NONBLOCKING {
  if (unit < asked_keys_) {
    const int k = asked_key_[at(unit)];
    stretch(k).strings() > 0 ? loud_[at(k)].key.ask(loop_, blows(k), d_, r_.data(), dr_.data())
                             : hammer_[at(k)].key.ask(loop_, blows(k), d_, r_.data(), dr_.data());
    return;
  }
  int first = 0, count = 0;
  rows_of_unit(unit, first, count);
  // A string's two rows stand together, the first of them up and down: its number is the string's.
  for (int i = first; i < first + count; i += kPairDirections) {
    const int s = irregular_row_[at(i)], k = key_of_[at(s)], c = s - key_[at(k)].first;
    const LoopLinesIn said = lines(r_.data(), s);
    if (stretch(k).strings() == 0 || !stretch(k).passed(c)) {
      string_[at(s)].string.ask(loop_, lines(d_, s), said, lines(dr_, s));
      continue;
    }
    // What a stretch pulls is not the string's own word: without it, as the string has said it.
    std::array<std::array<double, static_cast<std::size_t>(kLoopBlock)>, kPairDirections> own;
    for (std::size_t t = 0; t < own.size(); ++t)
      for (std::size_t m = 0; m < own[t].size(); ++m)
        own[t][m] = said[t][m] - stretch(k).pulls(c, static_cast<int>(t))[m];
    string_[at(s)].string.ask(loop_, lines(d_, s), {own[0].data(), own[1].data()}, lines(dr_, s));
  }
}

/// Declared in the header.
void LoopStrings::finish_unit(int unit) noexcept BDSM_NONBLOCKING {
  if (unit < struck_) return finish_key(struck_key_[at(unit)]);
  const int end = unit_[at(unit - struck_ + 1)];
  int waiting = -1;
  for (int k = unit_[at(unit - struck_)]; k < end; ++k) {
    if (k + 1 < end && !key_[at(k + 1)].in) string(key_[at(k + 1)].first).fetch();
    if (!key_[at(k)].in) waiting = finish_calm(k, waiting);  // else its own unit has it
  }
  say_last(waiting);
}

/// Declared in the header.
int LoopStrings::finish_calm(int k, int waiting) noexcept BDSM_NONBLOCKING {
  const Key& key = key_[at(k)];
  LoudKey* const stretched = stretch(k).strings() > 0 ? &loud_[at(k)].key : nullptr;
  const auto passed = [&](int s) noexcept BDSM_NONBLOCKING {
    return stretched != nullptr && stretched->passed(s - key.first);
  };
  const int end = key.first + key.strings;
  // 1. The rods, before any string wants to know where its end is along itself. Only a loud string's own has
  //    to wait for what the pass has done to it.
  for (int s = key.first; s < end; ++s)
    if (!passed(s) || !stretched->own_rods()) take_rod(s);

  // 2. The strings.
  LoopOutlook next = outlook_;
  for (int s = key.first; s < end; ++s) {
    if (s + 1 < end) string(s + 1).fetch();
    LoopString& x = string_[at(s)].string;
    const int i = s - key.first;
    next.look = (blocks_ + s) % kLooks == 0;
    if (passed(s)) {
      stretched->finish(i, d_, e_, floor_);
    } else {
      x.take(lines(d_, s));
      if (double* const motion = x.free_motion(); stretched != nullptr && motion != nullptr) {
        const bool rests = x.damped() && key.told == 1.0 && outlook_.loop == LoopDampers::down;
        stretched->glide(i, next.look, rests, motion);
        if (next.look) stretched->look(i, floor_);
      }
    }
    // Who is loud or leans does not sleep, and goes by its free partials: its stretch is reckoned with them.
    bool busy = false;
    if (stretched != nullptr) {
      level_[at(s)] = stretched->level(i);
      busy = level_[at(s)] > 0.0 || stretched->leans(i) > 0.0;
    }
    next.look = next.look && !busy;
    next.lifting = outlook_.lifting || busy;
    x.turn(key.told * x.full(), next);
    waiting = say(waiting, s);
  }

  // 3. What the rods will pull, and what leans on them.
  for (int s = key.first; s < end; ++s) go_on_rod(s);
  for (int s = key.first; s < end && stretched != nullptr; ++s) stretched->lean(s - key.first, r_.data());
  return waiting;
}

/// Declared in the header.
void LoopStrings::finish_key(int k) noexcept BDSM_NONBLOCKING {
  LoopKey& hammer = hammer_[at(k)].key;
  const Key& key = key_[at(k)];
  const bool stretches = stretch(k).strings() > 0;
  for (int s = key.first; s < key.first + key.strings; ++s)
    if (!stretches || !stretch(k).own_rods()) take_rod(s);
  stretches ? loud_[at(k)].key.take(loop_, d_, e_) : hammer.take(loop_, d_);
  for (int s = key.first; s < key.first + key.strings; ++s) {
    if (stretches) level_[at(s)] = stretch(k).level(s - key.first);
    go_on_rod(s);
  }
  if (hammer.near()) return hammer.open(key.told, r_.data());
  // The hammer has been caught: calm strings again, which have just been struck and will not sleep.
  hammer.leave();
  near_[at(k)] = false;
  int waiting = -1;
  for (int s = key.first; s < key.first + key.strings; ++s) {
    LoopString& x = string_[at(s)].string;
    LoopOutlook next = outlook_;
    next.lifting = next.lifting || level_[at(s)] > 0.0;
    x.turn(key.told * x.full(), next);
    waiting = say(waiting, s);
  }
  say_last(waiting);
}

/// Declared in the header.
void LoopStrings::take_rod(int s) noexcept BDSM_NONBLOCKING {
  if (rod_of_[at(s)] == kNoRod) return;
  Rod& x = rod_[at(rod_of_[at(s)])];
  x.string.take(lines(d_, x));
}

/// Declared in the header. No damper: the strength is 0.
void LoopStrings::go_on_rod(int s) noexcept BDSM_NONBLOCKING {
  if (rod_of_[at(s)] == kNoRod) return;
  Rod& x = rod_[at(rod_of_[at(s)])];
  LoopOutlook next = outlook_;
  next.look = (blocks_ + s) % kLooks == 0;
  x.string.turn(0.0, next);
  x.string.pull(lines(r_, x));
}

/// Declared in the header.
int LoopStrings::say(int waiting, int s) noexcept BDSM_NONBLOCKING {
  LoopString& x = string_[at(s)].string;
  if (!x.steps_through()) {
    x.pull(lines(r_, s));
    return waiting;
  }
  if (waiting < 0) return s;
  LoopString::pull(string_[at(waiting)].string, lines(r_, waiting), x, lines(r_, s));
  return -1;
}

/// Declared in the header.
void LoopStrings::say_last(int waiting) noexcept BDSM_NONBLOCKING {
  if (waiting >= 0) string_[at(waiting)].string.pull(lines(r_, waiting));
}

// ===========================================================================================================
// Queries
// ===========================================================================================================

/// Declared in the header.
double LoopStrings::energy() const noexcept {
  double all = 0.0;
  for (int k = 0; k < keys(); ++k)
    if (struck(k)) all += hammer(k).energy();
  for (int s = 0; s < strings(); ++s)
    for (int d = 0; d < kPairDirections && !struck(key_of_[at(s)]); ++d) all += string(s).energy(d);
  for (const Rod& x : rod_) all += x.string.energy(0);
  for (const Loud& x : loud_) all += x.key.energy();
  return all;
}

/// Declared in the header.
double LoopStrings::energy_at_most(double enough) const noexcept BDSM_NONBLOCKING {
  for (const bool near : near_)
    if (near) return std::numeric_limits<double>::infinity();
  for (const double level : level_)
    if (level > 0.0) return std::numeric_limits<double>::infinity();
  double all = 0.0;
  for (const String& s : string_) {
    all += s.string.energy_at_most();
    if (!(all <= enough)) return all;  // so written that what is no number ends it, too
  }
  for (const Rod& x : rod_) {
    all += 0.5 * x.string.energy_at_most();  // which counts its one direction twice
    if (!(all <= enough)) return all;
  }
  // The last question, for whoever leans moves, and the strings have said that already.
  for (const Loud& x : loud_)
    for (int i = 0; i < x.key.strings(); ++i)
      if (x.key.leans(i) > 0.0) return std::numeric_limits<double>::infinity();
  return all;
}

/// Declared in the header.
double LoopStrings::brought() const noexcept BDSM_NONBLOCKING {
  double all = 0.0;
  for (int i = 0; i < struck_; ++i) all += hammer(struck_key_[at(i)]).brought();
  return all;
}

/// Declared in the header.
const LoopString* LoopStrings::along(int s) const noexcept BDSM_NONBLOCKING {
  const int rod = rod_of_[at(s)];
  return rod == kNoRod ? nullptr : &rod_[at(rod)].string;
}

/// Declared in the header.
void LoopStrings::free_state(int s, double* state) const noexcept BDSM_NONBLOCKING {
  const int k = key_of_[at(s)];
  struck(k) ? hammer(k).free_state(s - key_[at(k)].first, state) : string(s).free_state(state);
}

/// Declared in the header.
LoopStrings::Census LoopStrings::census() const noexcept {
  Census c;
  for (int s = 0; s < strings(); ++s) {
    const LoopString& x = string(s);
    const int k = key_of_[at(s)];
    if (level_[at(s)] > 0.0) ++c.loud;
    if (stretch(k).strings() > 0 && stretch(k).leans(s - key_[at(k)].first) > 0.0) ++c.leaning;
    if (struck(key_of_[at(s)]))
      ++c.struck;
    else if (x.asleep())
      ++c.asleep;
    else if (x.form() == LoopString::Form::free)
      ++c.free;
    else
      ++(x.form() == LoopString::Form::own ? c.own : c.pressed);
  }
  return c;
}

}  // namespace bdsm
