// -- Output / MicLow: sources, channels, modes and their ringing --------------------------------------------
// OBJECT:    the steps of mic_low.hpp, and the reading of a grid from the air's file.
// INVARIANT: that header's.
// ENFORCED:  that header's.
// SEE:       mic_low.hpp (the method, step by step); tools/bdsmtools/mics/air.py (the file's numbers).

#include "bdsm/output/mic_low.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "bdsm/output/mic_vector.hpp"

namespace bdsm::output {

namespace {

constexpr double kPi = 3.14159265358979323846;
using Complex = std::complex<double>;

/// The slow rate is so many times the grid's highest frequency at least, so that the sixteen weights that
/// bring it back to 48 kHz tell the highest tone from its mirror image.
constexpr double kOver = 2.6;
/// Weights for one sample at 48 kHz, and how many of them lie before it.
constexpr int kTaps = 16, kBefore = 7;
/// The window's shape under the sinc.
constexpr double kBeta = 8.0;
/// The slow samples may lie so many ways between those at 48 kHz; more would be a strange step of the grid.
constexpr int kMostPhases = 960;
/// A grid without modes ends with its window: over so many of its slow samples it fades out.
constexpr int kFade = 32;

/// The array `<name><number>.<rest>` or `<name><number>` of the file.
TableArray array_of(const ModeTable& file, const char* name, int number, const char* rest) noexcept {
  char whole[48] = {};
  std::size_t at = std::strlen(name);
  std::memcpy(whole, name, at);
  if (number >= 100) whole[at++] = static_cast<char>('0' + number / 100 % 10);
  if (number >= 10) whole[at++] = static_cast<char>('0' + number / 10 % 10);
  whole[at++] = static_cast<char>('0' + number % 10);
  std::strncpy(whole + at, rest, sizeof whole - 1 - at);
  return file.find(whole);
}

/// How many sources a set has; 0 if there is no such set, or if it cannot be one.
int sources_of(const ModeTable& file, int set) noexcept {
  const TableArray s = array_of(file, "source", set, "");
  return s.is(s.rows, 6) && s.rows <= 1 << 16 ? static_cast<int>(s.rows) : 0;
}

/// Whether x is a whole number from least to most.
bool whole(double x, double least, double most) noexcept {
  return x >= least && x <= most && x == std::floor(x);
}
/// Entry i of a vector, as a whole number.
int count_at(const TableArray& a, std::size_t i) noexcept { return static_cast<int>(a.number(i)); }
/// n in blocks of eight.
int eights(int n) noexcept { return (n + 7) / 8; }

/// The modified Bessel function of order 0, by its series.
double bessel(double x) noexcept {
  double term = 1.0, sum = 1.0;
  for (int k = 1; k < 40; ++k) term *= x * x / (4.0 * k * k), sum += term;
  return sum;
}

/// After how many samples at 48 kHz those of `rate` lie as before; kMostPhases + 1 if never.
int phases_of(double rate) noexcept {
  for (int p = 1; p <= kMostPhases; ++p) {
    const double turns = p * rate / kMicRate;
    if (std::abs(turns - std::round(turns)) < 1e-9) return p;
  }
  return kMostPhases + 1;
}

}  // namespace

// ===========================================================================================================
// The files
// ===========================================================================================================

/// Finds the arrays; missing() says whether they are there.
MicModes::MicModes(const ModeTable& board, MicPulls pulls) noexcept
    : decay(board.find("mode.decay_per_s")),
      angular(board.find("mode.angular_per_s")),
      pattern(board.find("mode.pattern")),
      along(board.find("mode.along")),
      both(pulls == MicPulls::three) {}

/// The modes' number first, because the other arrays have to fit it.
const char* MicModes::missing() const noexcept {
  if (decay.first == nullptr || !decay.numbers || decay.cols != 1 ||
      !whole(static_cast<double>(decay.rows), 1, 4096))
    return "mode.decay_per_s";
  if (!angular.is(decay.rows, 1)) return "mode.angular_per_s";
  constexpr double kRounding = 1.0 - 1e-9;  // two modes as good as equal may stand either way round
  for (std::size_t m = 0; m < decay.rows; ++m) {
    if (!(decay.number(m) > 0.0 && decay.number(m) < 1e5)) return "mode.decay_per_s";
    if (!(angular.number(m) > 0.0 && angular.number(m) < 1e5)) return "mode.angular_per_s";
    const int its = static_cast<int>(m);
    if (m > 0 && undamped(its) < kRounding * undamped(its - 1)) return "mode.angular_per_s";
  }
  const auto moves = [&](const TableArray& g) noexcept {
    return g.is(decay.rows, g.cols) && g.cols > 0 && g.cols % 8 == 0 && g.cols <= 4096 && g.within(kMicMost);
  };
  if (!moves(pattern)) return "mode.pattern";
  if (both && !moves(along)) return "mode.along";
  return nullptr;
}

/// Where the arrays of one grid lie in the air's file; air.py says what each of them holds.
struct MicLow::Arrays {
  TableArray floor;                    ///< (1) z of the floor [m]
  TableArray step;                     ///< (1) from one frequency to the next [Hz]
  TableArray frequency;                ///< (F) the frequencies' numbers
  TableArray wave;                     ///< (F, 2) k and mu [1/m]
  TableArray share;                    ///< (F) the grid's share of the sound
  TableArray modes;                    ///< (2) the first stepped mode, and how many
  TableArray set;                      ///< (F) which set of sources
  TableArray channels;                 ///< (F) how many channels
  TableArray strength, strength_step;  ///< U, in blocks, and what 1 is worth in each
  TableArray drive, drive_step;        ///< V, the same
  TableArray rest, rest_step;          ///< the same
  // The patterns along the strings. A grid that has no channels for them has them share its own.
  TableArray along_channels;                       ///< (F) how many channels are theirs
  TableArray along_strength, along_strength_step;  ///< U of these, as `strength`
  TableArray along_rest, along_rest_step;          ///< as `rest`

  /// Finds them; those that are missing are empty.
  Arrays(const ModeTable& file, int number) noexcept
      : floor(file.find("air.floor_m")),
        step(array_of(file, "air", number, ".step_hz")),
        frequency(array_of(file, "air", number, ".frequency")),
        wave(array_of(file, "air", number, ".wave")),
        share(array_of(file, "air", number, ".share")),
        modes(array_of(file, "air", number, ".modes")),
        set(array_of(file, "air", number, ".set")),
        channels(array_of(file, "air", number, ".channels")),
        strength(array_of(file, "air", number, ".strength")),
        strength_step(array_of(file, "air", number, ".strength_step")),
        drive(array_of(file, "air", number, ".mode")),
        drive_step(array_of(file, "air", number, ".mode_step")),
        rest(array_of(file, "air", number, ".rest")),
        rest_step(array_of(file, "air", number, ".rest_step")),
        along_channels(array_of(file, "air", number, ".along_channels")),
        along_strength(array_of(file, "air", number, ".along_strength")),
        along_strength_step(array_of(file, "air", number, ".along_strength_step")),
        along_rest(array_of(file, "air", number, ".along_rest")),
        along_rest_step(array_of(file, "air", number, ".along_rest_step")) {}

  /// Whether the patterns along the strings have channels of their own.
  [[nodiscard]] bool apart() const noexcept { return along_channels.first != nullptr; }
  /// The first array for these patterns, so many groups of them, that is missing or does not fit the others;
  /// null if there is none. For arrays of which the rest is in order.
  [[nodiscard]] const char* missing_along(const ModeTable& file, int groups) const noexcept;
  /// How many sources the set of frequency f has.
  [[nodiscard]] int sources(const ModeTable& file, std::size_t f) const noexcept {
    return sources_of(file, count_at(set, f));
  }
};

/// How many there are of everything; from arrays that missing() has passed so far as it reads them.
struct MicLow::Shape {
  int frequencies = 0, modes = 0;
  int groups = 0, others = 0;  ///< patterns in eights: of both kinds, and for pulls up and down and across
  int size = 0, steps = 0, phases = 0;      ///< samples in the window, and that are stepped; places between
  double rate = 0.0;                        ///< the slow rate [Hz]
  int sets = 0;                             ///< sets of sources from the first that is used to the last
  int first_set = 0;                        ///< that first one
  std::size_t source_numbers = 0;           ///< places and directions of all of them, filled up to eights
  int most_sources = 0, most_channels = 0;  ///< at any frequency
  std::size_t strength_blocks = 0;          ///< of all frequencies
  std::size_t along_blocks = 0;  ///< the same for channels that only the patterns along the strings have

  /// Counts, and chooses the slow rate, for responses of `samples` samples at kMicRate.
  Shape(const ModeTable& file, const Arrays& a, const MicModes& board, int samples) noexcept
      : frequencies(static_cast<int>(a.frequency.rows)),
        modes(count_at(a.modes, 1)),
        groups(board.groups()),
        others(board.others()) {
    const auto count = static_cast<std::size_t>(frequencies);
    const double step = a.step.number(0), top = a.frequency.number(count - 1) * step;
    size = 16;
    while (size * step < kOver * top) size *= 2;
    rate = size * step;
    phases = phases_of(rate);
    // Modes ring on behind the window, to the end of what is asked for, and ringing() wants to see the first
    // sample there. Without modes nothing follows but the zeros that the last weights may ask for.
    const int all = static_cast<int>(std::ceil((samples + kLead) * rate / kMicRate)) + kTaps - kBefore + 1;
    steps = modes > 0 ? std::max(all, size + 1) : std::min(all, size + kTaps);
    int last_set = 0;
    first_set = 1 << 20;
    for (std::size_t f = 0; f < count; ++f) {
      first_set = std::min(first_set, count_at(a.set, f)), last_set = std::max(last_set, count_at(a.set, f));
      most_sources = std::max(most_sources, a.sources(file, f));
      most_channels = std::max(most_channels, count_at(a.channels, f));
      strength_blocks += static_cast<std::size_t>(eights(count_at(a.channels, f)));
      if (!board.both || !a.apart()) continue;
      most_channels = std::max(most_channels, count_at(a.along_channels, f));
      along_blocks += static_cast<std::size_t>(eights(count_at(a.along_channels, f)));
    }
    sets = last_set - first_set + 1;
    for (int s = 0; s < sets; ++s)
      source_numbers += 6 * 8 * static_cast<std::size_t>(eights(sources_of(file, first_set + s)));
  }
};

namespace {

/// Whether an array is the numbers of a Blocks16 of so many blocks times columns.
bool bytes_are(const TableArray& x, std::size_t columns) noexcept {
  return x.first != nullptr && !x.numbers && x.size() == columns * Blocks16::kColumn;
}

}  // namespace

/// Their channels first, whether these are their own or the grid's: `rest` is as wide as there are of them.
const char* MicLow::Arrays::missing_along(const ModeTable& file, int groups) const noexcept {
  const std::size_t count = frequency.rows, patterns = static_cast<std::size_t>(groups);
  const TableArray& its = apart() ? along_channels : channels;
  std::size_t strengths = 0, all = 0, blocks = 0;  // complex numbers in eights; channels; blocks of them
  if (!its.is(count, 1)) return "along_channels";
  for (std::size_t f = 0; f < count; ++f) {
    if (!whole(its.number(f), 1.0, 1 << 16)) return "along_channels";
    const auto here = static_cast<std::size_t>(eights(count_at(its, f)));
    blocks += here, all += static_cast<std::size_t>(count_at(its, f));
    strengths += here * static_cast<std::size_t>(sources(file, f));
  }
  if (apart() ? !bytes_are(along_strength, strengths) : along_strength.first != nullptr)
    return "along_strength";
  if (apart() ? !along_strength_step.is(blocks, 1) || !along_strength_step.within(kMicMost)
              : along_strength_step.first != nullptr)
    return "along_strength_step";
  if (!bytes_are(along_rest, patterns * all)) return "along_rest";
  if (!along_rest_step.is(patterns * count, 1) || !along_rest_step.within(kMicMost)) return "along_rest_step";
  return nullptr;
}

/// A grid says its step first of all.
bool MicLow::there(const ModeTable& air, int number) noexcept {
  return array_of(air, "air", number, ".step_hz").first != nullptr;
}

/// First the frequencies; then the sets of sources; then the channels at each frequency, and with them how
/// long the long arrays have to be; then what the patterns along the strings have; last the slow samples.
const char* MicLow::missing(const ModeTable& air, const MicModes& modes, int number) noexcept {
  const Arrays a(air, number);
  if (!a.floor.is(1, 1) || !(std::abs(a.floor.number(0)) < 100.0)) return "air.floor_m";
  // 1. The frequencies, one after the other.
  if (!a.step.is(1, 1) || !(a.step.number(0) >= 0.1 && a.step.number(0) <= 1000.0)) return "step_hz";
  const std::size_t count = a.frequency.rows;
  if (!a.frequency.is(count, 1) || count == 0 || count > 4096) return "frequency";
  for (std::size_t f = 0; f < count; ++f)
    if (!whole(a.frequency.number(f), f == 0 ? 1.0 : a.frequency.number(f - 1) + 1.0, 16384.0))
      return "frequency";
  const double top = a.frequency.number(count - 1) * a.step.number(0);
  if (top * kOver > kMicRate / 2.0) return "frequency";
  if (!a.wave.is(count, 2) || !a.wave.within(kMicMost)) return "wave";
  if (!a.share.is(count, 1) || !a.share.within(kMicMost)) return "share";
  if (!a.modes.is(2, 1) || !whole(a.modes.number(0), 0.0, 4096.0) || !whole(a.modes.number(1), 0.0, 4096.0) ||
      a.modes.number(0) + a.modes.number(1) > modes.modes())
    return "modes";
  // 2. The sets of sources. take_sources() copies all from the lowest that is used to the highest, so those
  //    between have to be there too, whether a frequency uses them or not.
  if (!a.set.is(count, 1)) return "set";
  int lowest = 999, highest = 0;
  for (std::size_t f = 0; f < count; ++f) {
    if (!whole(a.set.number(f), 0.0, 999.0)) return "set";
    lowest = std::min(lowest, count_at(a.set, f)), highest = std::max(highest, count_at(a.set, f));
  }
  for (int s = lowest; s <= highest; ++s)
    if (sources_of(air, s) == 0 || !array_of(air, "source", s, "").within(kMicMost)) return "set";
  // 3. The channels at each frequency, and whether the long arrays are as long as they say.
  if (!a.channels.is(count, 1)) return "channels";
  std::size_t strengths = 0, channels = 0, blocks = 0;  // complex numbers in eights; channels; blocks of them
  for (std::size_t f = 0; f < count; ++f) {
    if (!whole(a.channels.number(f), 1.0, 1 << 16)) return "channels";
    const auto its = static_cast<std::size_t>(eights(count_at(a.channels, f)));
    blocks += its, channels += static_cast<std::size_t>(count_at(a.channels, f));
    strengths += its * static_cast<std::size_t>(a.sources(air, f));
  }
  const auto stepped = static_cast<std::size_t>(eights(count_at(a.modes, 1)));
  const auto patterns = static_cast<std::size_t>(modes.others());
  if (!bytes_are(a.strength, strengths)) return "strength";
  if (!a.strength_step.is(blocks, 1) || !a.strength_step.within(kMicMost)) return "strength_step";
  // A grid that steps no modes has nothing that drives them.
  if (stepped == 0 ? a.drive.first != nullptr : !bytes_are(a.drive, stepped * channels)) return "mode";
  if (stepped == 0 ? a.drive_step.first != nullptr : !a.drive_step.is(stepped * count, 1)) return "mode_step";
  if (!a.drive_step.within(kMicMost)) return "mode_step";
  if (!bytes_are(a.rest, patterns * channels)) return "rest";
  if (!a.rest_step.is(patterns * count, 1) || !a.rest_step.within(kMicMost)) return "rest_step";
  if (modes.both)
    if (const char* its = a.missing_along(air, modes.groups() - modes.others()); its != nullptr) return its;
  // 4. The slow samples: they must lie between those at kMicRate as they did before some time, and there must
  //    be enough of them before the first sample that add() may be asked for.
  const double rate = Shape(air, a, modes, 1).rate;
  if (phases_of(rate) > kMostPhases || (kLead + kEarliest) * rate < kBefore * kMicRate) return "step_hz";
  return nullptr;
}

// ===========================================================================================================
// A thread's scratch
// ===========================================================================================================

/// For hear(): one frequency after the other.
struct MicLow::Hear {
  float *source_re, *source_im;    ///< [sources, filled up to eights]
  float *channel_re, *channel_im;  ///< [channels, the same]
  float *re, *im;                  ///< [modes or patterns, the same]
  std::size_t bytes;               ///< all of it

  /// Cuts `space`; a null pointer only counts the bytes.
  Hear(int sources, int channels, int modes, int patterns, std::byte* space) noexcept {
    Carver c(space);
    const auto wide = [](int n) noexcept { return 8 * static_cast<std::size_t>(eights(n)); };
    source_re = c.take<float>(wide(sources)), source_im = c.take<float>(wide(sources));
    channel_re = c.take<float>(wide(channels)), channel_im = c.take<float>(wide(channels));
    re = c.take<float>(wide(std::max(modes, patterns))), im = c.take<float>(wide(std::max(modes, patterns)));
    bytes = c.used();
  }
};

/// For ring(): eight modes or patterns.
struct MicLow::Ring {
  float* x;           ///< [sample][8]
  float* work;        ///< for the transform
  std::size_t bytes;  ///< all of it

  /// Cuts `space`; a null pointer only counts the bytes.
  Ring(int size, std::byte* space) noexcept {
    Carver c(space);
    x = c.take<float>(8 * static_cast<std::size_t>(size));
    work = c.take<float>(16 * static_cast<std::size_t>(size));
    bytes = c.used();
  }
};

// ===========================================================================================================
// Plan time
// ===========================================================================================================

/// What init() fills in, for good.
struct MicLow::Tables {
  One* at;            ///< [frequencies]
  const float** set;  ///< [sets of sources, from the first that is used on]: where each lies
  float* source;    ///< all of them: [set][place's x, y, z, direction's x, y, z][source, filled up to eights]
  float* strength;  ///< [frequency][block]: what 1 is worth
  float *drive, *rest;                 ///< the same
  float *along_strength, *along_rest;  ///< the same for the patterns along the strings
  float* answer;                       ///< see answer_, as the next four
  float* again;
  float* moves;
  Complex* pole;
  float* between;
};

/// The one list of what the grid takes from an arena: required_bytes() counts with it, init() takes with it.
MicLow::Tables MicLow::lay_out(Taker& taker, const Shape& s) noexcept {
  const auto count = static_cast<std::size_t>(s.frequencies), modes = static_cast<std::size_t>(s.modes),
             of_modes = static_cast<std::size_t>(eights(s.modes)),
             groups = static_cast<std::size_t>(s.groups), others = static_cast<std::size_t>(s.others),
             bins = static_cast<std::size_t>(s.size / 2 + 1), steps = static_cast<std::size_t>(s.steps);
  drive_ = taker.take<float>(of_modes * 2 * bins * 8);
  rest_ = taker.take<float>(groups * 2 * bins * 8);
  motion_ = taker.take<float>(steps * of_modes * 8);
  time_ = taker.take<float>(steps * groups * 8);
  Tables t;
  t.at = taker.take<One>(count);
  t.set = taker.take<const float*>(static_cast<std::size_t>(s.sets));
  t.source = taker.take<float>(s.source_numbers);
  t.strength = taker.take<float>(s.strength_blocks);
  t.drive = taker.take<float>(count * of_modes), t.rest = taker.take<float>(count * others);
  t.along_strength = taker.take<float>(s.along_blocks);
  t.along_rest = taker.take<float>(count * (groups - others));
  t.answer = taker.take<float>(count * of_modes * 16);
  t.again = taker.take<float>(of_modes * 16);
  t.moves = taker.take<float>(modes * groups * 8);
  t.pole = taker.take<Complex>(modes);
  t.between = taker.take<float>(static_cast<std::size_t>(s.phases) * kTaps);
  taker.add(RealFft<float>::required_bytes(s.size));
  return t;
}

/// lay_out() with a taker that takes nothing.
std::size_t MicLow::required_bytes(const ModeTable& air, const MicModes& modes, int number,
                                   int samples) noexcept {
  Taker count;
  MicLow().lay_out(count, Shape(air, Arrays(air, number), modes, samples));
  return count.bytes();
}

/// The lengths first, because the transform's depends on them; then the memory; then what the tables hold.
Status MicLow::init(Arena& arena, const ModeTable& air, const MicModes& modes, int number,
                    int samples) noexcept {
  if (number < 0 || number >= kGrids || samples < 1 || modes.missing() != nullptr ||
      missing(air, modes, number) != nullptr)
    return Status::invalid_argument;
  const Arrays a(air, number);
  const Shape s(air, a, modes, samples);
  step_hz_ = a.step.number(0), rate_ = s.rate, floor_m_ = a.floor.number(0);
  size_ = s.size, steps_ = s.steps, phases_ = s.phases;
  frequencies_ = s.frequencies, first_ = count_at(a.modes, 0), modes_ = s.modes;
  mode_groups_ = eights(modes_), groups_ = s.groups, others_ = s.others;
  most_sources_ = s.most_sources, most_channels_ = s.most_channels;

  Taker taker(arena);
  const Tables t = lay_out(taker, s);
  const Status made = to_t_.init(arena, size_);
  if (made != Status::ok) return made;
  if (arena.failed()) return Status::out_of_memory;

  take_sources(air, s, t);
  take_modes(modes, t);
  take_frequencies(air, a, s, t);
  if (modes.both) take_along(a, s, air, t);
  take_weights(t);
  scratch_ = std::max(Hear(most_sources_, most_channels_, modes_, 8 * groups_, nullptr).bytes,
                      Ring(size_, nullptr).bytes);
  return Status::ok;
}

/// Turned on their side: all sources' x, then all y, and so on, as sources() reads them.
void MicLow::take_sources(const ModeTable& air, const Shape& s, const Tables& t) noexcept {
  float* to = t.source;
  for (int n = 0; n < s.sets; ++n) {
    const TableArray set = array_of(air, "source", s.first_set + n, "");
    const std::size_t wide = 8 * static_cast<std::size_t>(eights(sources_of(air, s.first_set + n)));
    t.set[n] = to;
    for (std::size_t x = 0; x < 6; ++x, to += wide)
      for (std::size_t i = 0; i < wide; ++i)
        // Beyond the last source its copies: they are worked out and never used, but must not divide by zero.
        to[i] = static_cast<float>(set.number(std::min(i, set.rows - 1), x));
  }
}

/// a1 and a2 of the overview, for eight modes side by side. A mode's g for the patterns along the strings
/// stand behind those for the others, so that join() has one product for both.
void MicLow::take_modes(const MicModes& modes, const Tables& t) noexcept {
  const double period = 1.0 / rate_;
  const std::size_t others = modes.pattern.cols, all = 8 * static_cast<std::size_t>(groups_);
  for (int m = 0; m < modes_; ++m) {
    const auto i = static_cast<std::size_t>(first_ + m);
    const double sigma = modes.decay.number(i), w = modes.angular.number(i);
    t.pole[m] = {-sigma, w};
    t.again[16 * (m / 8) + m % 8] =
        static_cast<float>(2.0 * std::exp(-sigma * period) * std::cos(w * period));
    t.again[16 * (m / 8) + 8 + m % 8] = static_cast<float>(-std::exp(-2.0 * sigma * period));
    float* const moves = t.moves + static_cast<std::size_t>(m) * all;
    for (std::size_t q = 0; q < others; ++q) moves[q] = static_cast<float>(modes.pattern.number(i, q));
    for (std::size_t q = others; q < all; ++q)
      moves[q] = static_cast<float>(modes.along.number(i, q - others));
  }
  pole_ = t.pole, again_ = t.again, moves_ = t.moves;
}

/// The grid's share goes into the numbers that each frequency is multiplied with anyway: into the modes'
/// answers, and into what 1 is worth in `rest`.
void MicLow::take_frequencies(const ModeTable& air, const Arrays& a, const Shape& s,
                              const Tables& t) noexcept {
  const double period = 1.0 / rate_;
  const std::byte *strength = a.strength.first, *drive = a.drive.first, *rest = a.rest.first;
  std::size_t block = 0;  // of the strengths, over all frequencies
  for (int f = 0; f < frequencies_; ++f) {
    const auto i = static_cast<std::size_t>(f);
    One& one = t.at[f];
    const int channels = count_at(a.channels, i);
    const double share = a.share.number(i);
    one.number = count_at(a.frequency, i);
    one.turns_per_m = static_cast<float>(a.wave.number(i, 0) / (2.0 * kPi));
    one.loss_per_m = static_cast<float>(a.wave.number(i, 1));
    one.source = t.set[count_at(a.set, i) - s.first_set];
    one.strength = {strength, t.strength + block, eights(channels), a.sources(air, i)};
    one.drive = {drive, t.drive + static_cast<std::ptrdiff_t>(f) * mode_groups_, mode_groups_, channels};
    one.rest = {rest, t.rest + static_cast<std::ptrdiff_t>(f) * others_, others_, channels};
    strength += one.strength.bytes(), drive += one.drive.bytes(), rest += one.rest.bytes();
    for (int b = 0; b < one.strength.blocks; ++b, ++block)
      t.strength[block] = static_cast<float>(a.strength_step.number(block));
    for (int b = 0; b < mode_groups_; ++b) {
      const std::size_t n = i * static_cast<std::size_t>(mode_groups_) + static_cast<std::size_t>(b);
      t.drive[n] = static_cast<float>(a.drive_step.number(n));
    }
    for (int b = 0; b < others_; ++b) {
      const std::size_t n = i * static_cast<std::size_t>(others_) + static_cast<std::size_t>(b);
      t.rest[n] = static_cast<float>(a.rest_step.number(n) * share);
    }
    const Complex iw(0.0, 2.0 * kPi * one.number * step_hz_);
    for (int m = 0; m < modes_; ++m) {
      const Complex pole = t.pole[m], other = std::conj(pole);
      const Complex answers = iw * iw / ((iw - pole) * (iw - other));  // R
      const Complex steps =
          (1.0 - std::exp((pole - iw) * period)) * (1.0 - std::exp((other - iw) * period));  // D
      const Complex whole_answer = share * answers * steps;
      float* const lane = t.answer + (static_cast<std::ptrdiff_t>(f) * mode_groups_ + m / 8) * 16 + m % 8;
      lane[0] = static_cast<float>(whole_answer.real()), lane[8] = static_cast<float>(whole_answer.imag());
    }
  }
  at_ = t.at, answer_ = t.answer;
}

/// Two more matrices for each frequency, or one, if these patterns share the grid's channels.
void MicLow::take_along(const Arrays& a, const Shape& s, const ModeTable& air, const Tables& t) noexcept {
  const int groups = s.groups - s.others;
  const std::byte *strength = a.along_strength.first, *rest = a.along_rest.first;
  std::size_t block = 0;  // of the strengths, over all frequencies
  for (int f = 0; f < frequencies_; ++f) {
    const auto i = static_cast<std::size_t>(f);
    One& one = t.at[f];
    const int channels = count_at(a.apart() ? a.along_channels : a.channels, i);
    if (a.apart()) {
      one.along_strength = {strength, t.along_strength + block, eights(channels), a.sources(air, i)};
      strength += one.along_strength.bytes();
      for (int b = 0; b < one.along_strength.blocks; ++b, ++block)
        t.along_strength[block] = static_cast<float>(a.along_strength_step.number(block));
    }
    one.along_rest = {rest, t.along_rest + static_cast<std::ptrdiff_t>(f) * groups, groups, channels};
    rest += one.along_rest.bytes();
    for (int b = 0; b < groups; ++b) {
      const std::size_t n = i * static_cast<std::size_t>(groups) + static_cast<std::size_t>(b);
      t.along_rest[n] = static_cast<float>(a.along_rest_step.number(n) * a.share.number(i));
    }
  }
}

/// A sinc under a Kaiser window, for every place that a sample at kMicRate has between two slow ones. Its
/// weights add up to the ratio of the rates: for one newton during a sample at kMicRate.
void MicLow::take_weights(const Tables& t) noexcept {
  for (int p = 0; p < phases_; ++p) {
    const double at = p * rate_ / kMicRate, part = at - std::floor(at + 1e-9);
    double w[kTaps], sum = 0.0;
    for (int i = 0; i < kTaps; ++i) {
      const double x = i - kBefore - part, u = x / (0.5 * kTaps), q = 1.0 - u * u;
      const double sinc = std::abs(x) < 1e-9 ? 1.0 : std::sin(kPi * x) / (kPi * x);
      w[i] = q > 0.0 ? sinc * bessel(kBeta * std::sqrt(q)) / bessel(kBeta) : 0.0;
      sum += w[i];
    }
    for (int i = 0; i < kTaps; ++i)
      t.between[kTaps * p + i] = static_cast<float>(w[i] / sum * rate_ / kMicRate);
  }
  between_ = t.between;
}

// ===========================================================================================================
// What the microphone hears of the sources, and what that drives
// ===========================================================================================================

/// Steps 1 to 3 of the overview, frequency after frequency: three products, each of which makes the next
/// one's numbers, and one or two more for the patterns along the strings.
void MicLow::hear(int piece, const MicShot& shot, int curves, std::byte* scratch) noexcept {
  const Hear s(most_sources_, most_channels_, modes_, 8 * groups_, scratch);
  const std::ptrdiff_t bins = size_ / 2 + 1;
  for (int f = kTogether * piece; f < std::min(kTogether * (piece + 1), frequencies_); ++f) {
    const One& one = at_[f];
    std::complex<float> a(static_cast<float>(shot.pressure)), b(static_cast<float>(shot.motion));
    if (shot.curves != nullptr) {
      const float* const q = shot.curves + 4 * static_cast<std::ptrdiff_t>(curves + f);
      a = {q[0], q[1]}, b = {q[2], q[3]};
    }
    sources(one, shot, a, b, s.source_re, s.source_im);
    multiply(one.strength, s.source_re, s.source_im, s.channel_re, s.channel_im);
    // The modes' drives, each times what its mode makes of it.
    multiply(one.drive, s.channel_re, s.channel_im, s.re, s.im);
    for (int g = 0; g < mode_groups_; ++g) {
      const float* const answer = answer_ + (static_cast<std::ptrdiff_t>(f) * mode_groups_ + g) * 16;
      const Eight ar = Eight::load(answer), ai = Eight::load(answer + 8);
      const Eight dr = Eight::load(s.re + 8 * g), di = Eight::load(s.im + 8 * g);
      float* const to = drive_ + (2 * bins * g + one.number) * 8;
      fmadd(ar, dr, -(ai * di)).store(to);
      fmadd(ar, di, ai * dr).store(to + 8 * bins);
    }
    // And what all other modes do in the patterns at once.
    const auto all_others = [&](const Blocks16& rest, int first) noexcept {
      multiply(rest, s.channel_re, s.channel_im, s.re, s.im);
      for (int g = 0; g < rest.blocks; ++g) {
        float* const to = rest_ + (2 * bins * (first + g) + one.number) * 8;
        Eight::load(s.re + 8 * g).store(to), Eight::load(s.im + 8 * g).store(to + 8 * bins);
      }
    };
    all_others(one.rest, 0);
    if (groups_ == others_) continue;
    if (one.along_strength.blocks > 0)  // the patterns along the strings have channels of their own
      multiply(one.along_strength, s.source_re, s.source_im, s.channel_re, s.channel_im);
    all_others(one.along_rest, others_);
  }
}

/// Pressure p and gradient g at the microphone give the signal a p - b (i / k) g . aim: the air's motion
/// times rho c is (i / k) grad p in a wave e^(i w t).
void MicLow::sources(const One& one, const MicShot& shot, std::complex<float> a, std::complex<float> b,
                     float* re, float* im) const noexcept {
  const int count = one.strength.columns;
  const std::ptrdiff_t wide = 8 * static_cast<std::ptrdiff_t>(eights(count));
  const float *const cx = one.source, *const cy = cx + wide, *const cz = cy + wide, *const nx = cz + wide,
                     *const ny = nx + wide, *const nz = ny + wide;
  const float k = 2.0F * static_cast<float>(kPi) * one.turns_per_m, mu = one.loss_per_m;
  const bool moves = b != std::complex<float>(0.0F);
  const Eight ar = Eight::of(a.real()), ai = Eight::of(a.imag()), br = Eight::of(b.real() / k),
              bi = Eight::of(b.imag() / k);
  const Eight px = Eight::of(static_cast<float>(shot.place.x)),
              py = Eight::of(static_cast<float>(shot.place.y)),
              pz = Eight::of(static_cast<float>(shot.place.z));
  const Eight ax = Eight::of(static_cast<float>(shot.aim.x)), ay = Eight::of(static_cast<float>(shot.aim.y)),
              az = Eight::of(static_cast<float>(shot.aim.z));
  // The window begins kLead samples before the first sound: so long a way counts as none.
  const double begins = shot.first_s - static_cast<double>(kLead) / kMicRate;
  const Eight begin = Eight::of(static_cast<float>(begins * shot.sound_m_s));
  const Eight straight = Eight::of(static_cast<float>(shot.straight_m)),
              twice_floor = Eight::of(static_cast<float>(2.0 * floor_m_));
  const Eight wave = Eight::of(k), turns = Eight::of(-one.turns_per_m), loss = Eight::of(mu),
              one_ = Eight::of(1.0F);
  const Eight round = Eight::of(static_cast<float>(0.25 / kPi));
  for (int s = 0; s < count; s += 8) {
    Eight sum_re = Eight::zero(), sum_im = Eight::zero();
    const Eight dx = px - Eight::load(cx + s), dy = py - Eight::load(cy + s), sx = Eight::load(nx + s),
                sy = Eight::load(ny + s);
    for (int image = 0; image < 2; ++image) {  // the source, and its mirror image under the floor
      const Eight z = Eight::load(cz + s), up = Eight::load(nz + s);
      const Eight dz = image == 0 ? pz - z : pz - (twice_floor - z), sz = image == 0 ? up : -up;
      const Eight way = root(fmadd(dx, dx, fmadd(dy, dy, dz * dz))), v = one_ / way;
      Eight sine, cosine;
      sine_and_cosine(turns * (way - begin), sine, cosine);
      const Eight size = round * v * exponential(-(loss * (way - straight)));
      const Eight gr = size * cosine, gi = size * sine;  // G
      // The slope of G along the source's direction: (mu + 1/R + i k) G / R times (d . n), d the way to here.
      const Eight across = fmadd(dx, sx, fmadd(dy, sy, dz * sz));
      const Eight ur = (loss + v) * v, ui = wave * v;
      const Eight fr = ur * gr - ui * gi, fi = ur * gi + ui * gr;
      const Eight pr = fr * across, pi = fi * across;
      sum_re = sum_re + (ar * pr - ai * pi), sum_im = sum_im + (ar * pi + ai * pr);
      if (!moves) continue;
      // Its gradient at the microphone along the aim: G's second slope over R^2 times (d . n) (d . aim), and
      // the first times n . aim.
      const Eight vv = v * v, three = Eight::of(3.0F);
      const Eight qr = -(loss * loss - wave * wave + three * loss * v + three * vv) * vv;
      const Eight qi = -((wave + wave) * loss + three * wave * v) * vv;
      const Eight hr = qr * gr - qi * gi, hi = qr * gi + qi * gr;
      const Eight both = fmadd(dx, ax, fmadd(dy, ay, dz * az)) * across;
      const Eight facing = fmadd(sx, ax, fmadd(sy, ay, sz * az));
      const Eight dr = hr * both + fr * facing, di = hi * both + fi * facing;
      sum_re = sum_re + (br * di + bi * dr),
      sum_im = sum_im + (bi * di - br * dr);  // - b (i / k) (dr + i di)
    }
    sum_re.store(re + s), sum_im.store(im + s);
  }
}

// ===========================================================================================================
// Ringing
// ===========================================================================================================

/// The groups of modes come first, then those of patterns. Both begin with the way back into time; the modes
/// go on by the recursion, the patterns' samples are the result as they are.
void MicLow::ring(int piece, std::byte* scratch) noexcept {
  const Ring s(size_, scratch);
  const std::ptrdiff_t bins = size_ / 2 + 1;
  const int within = std::min(size_, steps_);
  if (piece >= mode_groups_) {  // eight patterns: what the other modes do, as it is
    const int g = piece - mode_groups_;
    const float* const from = rest_ + 2 * bins * g * 8;
    to_t_.inverse(from, from + 8 * bins, s.x, s.work);
    if (modes_ == 0)  // the board itself still sounds a little where the window ends
      for (int k = std::max(size_ - kFade, 0); k < size_; ++k) {
        const double left = (size_ - k - 0.5) / kFade;
        const Eight fade = Eight::of(static_cast<float>(0.5 - 0.5 * std::cos(kPi * left)));
        (fade * Eight::load(s.x + 8 * k)).store(s.x + 8 * k);
      }
    const std::ptrdiff_t apart = static_cast<std::ptrdiff_t>(groups_) * 8;
    for (int k = 0; k < within; ++k) Eight::load(s.x + 8 * k).store(time_ + k * apart + 8 * g);
    for (int k = within; k < steps_; ++k) Eight::zero().store(time_ + k * apart + 8 * g);
    return;
  }
  const float* const from = drive_ + 2 * bins * piece * 8;
  to_t_.inverse(from, from + 8 * bins, s.x, s.work);
  const std::ptrdiff_t apart = static_cast<std::ptrdiff_t>(mode_groups_) * 8;
  const Eight a1 = Eight::load(again_ + 16 * piece), a2 = Eight::load(again_ + 16 * piece + 8);
  Eight last = Eight::zero(), before = Eight::zero();
  for (int k = 0; k < steps_; ++k) {
    const Eight drive = k < within ? Eight::load(s.x + 8 * k) : Eight::zero();
    const Eight now = fmadd(a1, last, fmadd(a2, before, drive));
    now.store(motion_ + k * apart + 8 * piece);
    before = last, last = now;
  }
}

/// One product, [time][mode] times [mode][pattern], added to what ring() left there of the other modes.
void MicLow::join(int piece) noexcept {
  const int from = kStretch * piece, rows = std::min(kStretch, steps_ - from);
  const std::size_t modes = 8 * static_cast<std::size_t>(mode_groups_),
                    patterns = 8 * static_cast<std::size_t>(groups_);
  add_product({motion_ + static_cast<std::size_t>(from) * modes, modes}, {moves_, patterns},
              time_ + static_cast<std::size_t>(from) * patterns, patterns, rows, modes_, groups_);
}

// ===========================================================================================================
// The result
// ===========================================================================================================

/// The sample lies somewhere between two slow ones; where, comes round after phases_ samples.
void MicLow::add(int t, float* to, float* along) const noexcept {
  const int at = t + kLead, phase = at % phases_;
  const int k = static_cast<int>(std::floor(at * rate_ / kMicRate + 1e-9)) - kBefore;
  if (modes_ == 0 && k >= size_) return;  // the window is over, and no mode rings on
  const float* const w = between_ + static_cast<std::ptrdiff_t>(kTaps) * phase;
  const std::ptrdiff_t apart = static_cast<std::ptrdiff_t>(groups_) * 8;
  const float* const from = time_ + k * apart;
  for (int g = 0; g < groups_; ++g) {
    float* const its = g < others_ ? to + 8 * g : along + 8 * (g - others_);
    Eight sum = Eight::load(its);
    for (int i = 0; i < kTaps; ++i) sum = fmadd(Eight::of(w[i]), Eight::load(from + i * apart + 8 * g), sum);
    sum.store(its);
  }
}

/// Two samples of a mode that nothing drives say how it goes on for ever.
void MicLow::ringing(std::complex<double>* a) const noexcept {
  if (modes_ == 0) return;
  const int k = size_;  // the first sample that nothing drives
  const std::ptrdiff_t apart = static_cast<std::ptrdiff_t>(mode_groups_) * 8;
  const double from_first =
      static_cast<double>(kLead) / kMicRate - (k - 1) / rate_;  // back to the first sound [s]
  for (int m = 0; m < modes_; ++m) {
    // Sample k - 1 is 2 Re B and sample k is 2 Re(B z), z = e^(s T): two equations for the two parts of B.
    const Complex z = std::exp(pole_[m] / rate_);
    const double v0 = static_cast<double>(motion_[(k - 1) * apart + m]),
                 v1 = static_cast<double>(motion_[k * apart + m]);
    const double re = 0.5 * v0, im = (re * z.real() - 0.5 * v1) / z.imag();
    a[first_ + m] += Complex(re, im) * std::exp(pole_[m] * from_first) * (rate_ / kMicRate);
  }
}

}  // namespace bdsm::output
