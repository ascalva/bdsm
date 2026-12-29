// -- Output / MicBand: arrivals, histories, frequencies, waves, and back into time --------------------------
// OBJECT:    the five steps of mic_band.hpp, and the reading of a band from the board's file.
// INVARIANT: that header's.
// ENFORCED:  that header's.
// SEE:       mic_band.hpp (the method, step by step); tools/bdsmtools/mics/bands.py (the file's numbers).

#include "bdsm/output/mic_band.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <type_traits>

#include "bdsm/output/mic_vector.hpp"

namespace bdsm::output {

namespace {

constexpr double kPi = 3.14159265358979323846;

// ===========================================================================================================
// What the builder chooses for itself
// ===========================================================================================================
// Measured against the exact filters of ADR-0007 on 25 December 2026 (its section 13.4): finer grids, longer
// bumps and smaller shares made no table noticeably better.

/// The largest cell in each band [m]: a third of the shortest wave in the air in the lowest one, half of it
/// in the highest, where many arrivals share a cell's error. A board that moves in waves shorter than the
/// air's needs smaller ones: a cell for each half wave, and one more.
constexpr std::array<double, MicBand::kBands> kCell{0.026, 0.0165, 0.0125};
/// Cells that a row may have: lengths that the sums over sines have.
constexpr std::array<int, 7> kCells{64, 96, 128, 192, 256, 384, 512};
/// Numbers that a history may have.
constexpr std::array<int, 7> kLengths{64, 96, 128, 192, 256, 384, 512};
/// A history has so many numbers for each frequency at least: the bump's spectrum needs room beside the band.
constexpr double kBeside = 1.19;
/// Numbers that a bump covers.
constexpr std::array<int, MicBand::kBands> kTaps{5, 4, 4};
/// What a place may leave out of the board's waves: at rest, and while the hand moves [dB under the whole].
constexpr std::array<double, MicBand::kBands> kShareDb{32.0, 27.0, 21.0}, kMovingShareDb{28.0, 20.0, 15.0};
/// Steps of the table of bumps between two numbers of a history.
constexpr int kBump = 512;
/// Numbers behind the end of a history: bumps that run over it are written there and belong to its beginning.
constexpr int kOver = 8;

/// The first of the numbers that is not less than n; 0 if there is none.
template <std::size_t N>
int at_least(const std::array<int, N>& from, double n) noexcept {
  for (const int x : from)
    if (x >= n) return x;
  return 0;
}

/// 0 up to a, 1 from b on, half a cosine over the logarithm between them.
double fade_in(double f, double a, double b) noexcept {
  const double along = std::clamp(std::log(std::max(f, 1e-9) / a) / std::log(b / a), 0.0, 1.0);
  return 0.5 - 0.5 * std::cos(kPi * along);
}

/// A bump's height at u, from -1 to 1 over its whole width: e^(beta (sqrt(1 - u^2) - 1)), which is as narrow
/// in time and in frequency as a shape of so few numbers can be (Barnett and others, 2019).
double bump_at(double u, double beta) noexcept {
  const double q = 1.0 - u * u;
  return q > 0.0 ? std::exp(beta * (std::sqrt(q) - 1.0)) : 0.0;
}

/// The bump's own spectrum at `turns` turns for each number of the history: the sum over its width.
double bump_spectrum(double turns, int taps, double beta) noexcept {
  constexpr int kPoints = 1024;
  double sum = 0.0;
  for (int i = 1; i < kPoints; ++i) {  // the ends are next to nothing
    const double u = 2.0 * i / kPoints - 1.0;
    sum += bump_at(u, beta) * std::cos(2.0 * kPi * turns * u * 0.5 * taps);
  }
  return sum * taps / kPoints;
}

/// The array `band<number>.<name>` of the file.
TableArray array_of(const ModeTable& file, int number, const char* name) noexcept {
  char whole[32] = "band0.";
  whole[4] = static_cast<char>('0' + number);
  std::strncpy(whole + 6, name, sizeof whole - 7);
  return file.find(whole);
}

/// Whether x is a whole number from least to most.
bool whole(double x, double least, double most) noexcept {
  return x >= least && x <= most && x == std::floor(x);
}

/// What the arrays of one kind of patterns are called, behind the band's own name.
struct Names {
  const char *patterns, *waves, *wave, *answer, *step, *power;
};
/// For the pulls up and down and across, and for those along the strings.
constexpr std::array<Names, 2> kNames{
    {{"patterns", "functions", "function", "answer", "step", "power"},
     {"along_patterns", "along_functions", "along_function", "along_answer", "along_step", "along_power"}}};

}  // namespace

// ===========================================================================================================
// The file
// ===========================================================================================================

/// Where the arrays of one band lie in the board's file; bands.py says what each of them holds.
struct MicBand::Arrays {
  /// What belongs to one kind of patterns (kNames).
  struct Its {
    const Names& name;    ///< what they are called
    TableArray patterns;  ///< (1) how many
    TableArray waves;     ///< (groups) how many of the board's waves each group of frequencies has
    TableArray wave;      ///< (all groups' waves, 2) bytes: half waves along, and across
    TableArray answer;    ///< bytes: B
    TableArray step;      ///< what 1 in B is worth, a number for each frequency and wave
    TableArray power;     ///< in the same order: the sum of |B|^2 over the patterns

    /// Finds them; those that are missing are empty.
    Its(const ModeTable& file, int number, const Names& its_name) noexcept
        : name(its_name),
          patterns(array_of(file, number, name.patterns)),
          waves(array_of(file, number, name.waves)),
          wave(array_of(file, number, name.wave)),
          answer(array_of(file, number, name.answer)),
          step(array_of(file, number, name.step)),
          power(array_of(file, number, name.power)) {}
    /// The first of them that is missing or does not fit the others, in a band of so many frequencies; null
    /// if there is none.
    [[nodiscard]] const char* missing(int band_frequencies) const noexcept;
  };

  TableArray size;         ///< (2) the board's sides [m]
  TableArray window;       ///< (1) [s]
  TableArray edge;         ///< (4) where the band fades in and out [Hz]
  TableArray first;        ///< (1) the number of the first frequency
  TableArray frequencies;  ///< (1) how many
  Its its[kKinds];         ///< for the pulls up and down and across, and for those along the strings
  int kinds;               ///< how many of these two are asked for

  /// Finds them; those that are missing are empty.
  Arrays(const ModeTable& file, int number, MicPulls pulls) noexcept
      : size(file.find("board.size_m")),
        window(array_of(file, number, "window_s")),
        edge(array_of(file, number, "edge_hz")),
        first(array_of(file, number, "first")),
        frequencies(array_of(file, number, "frequencies")),
        its{{file, number, kNames[0]}, {file, number, kNames[1]}},
        kinds(pulls == MicPulls::three ? 2 : 1) {}
};

/// Read from arrays that missing() has passed so far as this reads them. "Of all" means of both kinds of
/// patterns, as far as they are asked for.
struct MicBand::Shape {
  int frequencies = 0, choices = 0;  ///< and how many groups of frequencies share a choice of waves
  int patterns = 0;                  ///< of all; a multiple of sixteen
  int out = 0;                       ///< samples in the window
  int nx = 0, ny = 0;                ///< cells along and across the board; 0: no grid is fine enough
  int length = 0;                    ///< of a history; 0: there is none so long
  int widest = 0;                    ///< the most waves that a group has, filled up to eights
  int most_i = 0, most_j = 0;        ///< the most half waves
  std::size_t waves = 0;             ///< of all groups together
  std::size_t numbers = 0;           ///< [frequency][wave filled up to eights] of all groups

  /// Counts, and chooses the cells and the histories' length for the band.
  Shape(const Arrays& a, int number) noexcept
      : frequencies(static_cast<int>(a.frequencies.number(0))),
        choices((frequencies + kGroup - 1) / kGroup),
        out(static_cast<int>(std::lround(a.window.number(0) * kMicRate))) {
    for (int kind = 0; kind < a.kinds; ++kind) {
      const Arrays::Its& its = a.its[kind];
      patterns += static_cast<int>(its.patterns.number(0));
      std::size_t own = 0;  // this kind's waves
      for (int g = 0; g < choices; ++g) {
        const int n = static_cast<int>(its.waves.number(static_cast<std::size_t>(g)));
        const int filled = (n + 7) / 8 * 8;
        widest = std::max(widest, filled);
        own += static_cast<std::size_t>(n);
        numbers += static_cast<std::size_t>(filled) * static_cast<std::size_t>(frequencies_of(g));
      }
      for (std::size_t n = 0; n < own; ++n) {
        most_i = std::max(most_i, static_cast<int>(its.wave.byte(2 * n)));
        most_j = std::max(most_j, static_cast<int>(its.wave.byte(2 * n + 1)));
      }
      waves += own;
    }
    length = at_least(kLengths, kBeside * frequencies);
    const double cell = kCell[static_cast<std::size_t>(number)] * 1.02;  // a hair more is no harm
    nx = at_least(kCells, std::max(a.size.number(0) / cell, most_i + 1.0));
    ny = at_least(kCells, std::max(a.size.number(1) / cell, most_j + 1.0));
  }
  /// How many frequencies group g has.
  [[nodiscard]] int frequencies_of(int g) const noexcept {
    return std::min(kGroup, frequencies - g * kGroup);
  }
};

/// A band says its window first of all.
bool MicBand::there(const ModeTable& file, int number) noexcept {
  return array_of(file, number, "window_s").first != nullptr;
}

/// First how many patterns and waves there are; then the long arrays, which have to be as long as that says.
const char* MicBand::Arrays::Its::missing(int band_frequencies) const noexcept {
  if (!patterns.is(1, 1) || !whole(patterns.number(0) / Tiles8::kRows, 1.0, 256.0)) return name.patterns;
  const auto choices = static_cast<std::size_t>((band_frequencies + kGroup - 1) / kGroup);
  if (!waves.is(choices, 1)) return name.waves;
  for (std::size_t g = 0; g < choices; ++g)
    if (!whole(waves.number(g), 1.0, 65000.0)) return name.waves;
  std::size_t all = 0, entries = 0;
  for (std::size_t g = 0; g < choices; ++g) {
    const auto n = static_cast<std::size_t>(waves.number(g));
    all += n;
    entries += n * std::min<std::size_t>(kGroup, static_cast<std::size_t>(band_frequencies) - g * kGroup);
  }
  if (wave.first == nullptr || wave.numbers || wave.size() != 2 * all) return name.wave;
  for (std::size_t n = 0; n < 2 * all; ++n)
    if (wave.byte(n) == 0) return name.wave;
  const auto tiles = static_cast<std::size_t>(patterns.number(0)) / Tiles8::kRows;
  if (answer.first == nullptr || answer.numbers || answer.size() != entries * tiles * Tiles8::kColumn)
    return name.answer;
  const auto numbers_are = [&](const TableArray& x) noexcept {
    return x.first != nullptr && x.numbers && x.size() == entries && x.within(kMicMost);
  };
  if (!numbers_are(step)) return name.step;
  if (!numbers_are(power)) return name.power;
  return nullptr;
}

/// First what both kinds of patterns share; then each kind; last whether the builder has a grid of cells and
/// a length of history that fit the band.
const char* MicBand::missing(const ModeTable& file, int number, MicPulls pulls) noexcept {
  const Arrays a(file, number, pulls);
  // 1. What they share.
  if (!a.size.is(2, 1) || !(a.size.number(0) > 0.1 && a.size.number(1) > 0.1 && a.size.number(0) < 10.0 &&
                            a.size.number(1) < 10.0))
    return "board.size_m";
  if (!a.window.is(1, 1) || !(a.window.number(0) > 0.0 && a.window.number(0) < 1.0)) return "window_s";
  const double samples = a.window.number(0) * kMicRate;
  const int out = static_cast<int>(std::lround(samples));
  if (std::abs(samples - out) > 1e-6 || !RealFft<float>::possible(out) || !RealFft<float>::possible(out / 2))
    return "window_s";
  if (!a.edge.is(4, 1)) return "edge_hz";
  if (!(a.edge.number(0) > 0.0 && a.edge.number(0) < a.edge.number(1) &&
        a.edge.number(1) <= a.edge.number(2) && a.edge.number(2) < a.edge.number(3) &&
        a.edge.number(3) <= kMicRate / 2.0))
    return "edge_hz";
  if (!a.first.is(1, 1) || !whole(a.first.number(0), 0.0, 1e6) || std::fmod(a.first.number(0), 2.0) != 0.0)
    return "first";
  if (!a.frequencies.is(1, 1) || !whole(a.frequencies.number(0), 1.0, 4096.0)) return "frequencies";
  if (a.first.number(0) + a.frequencies.number(0) > out / 2) return "frequencies";
  // 2. Each kind's own.
  for (int kind = 0; kind < a.kinds; ++kind)
    if (const char* its = a.its[kind].missing(static_cast<int>(a.frequencies.number(0))); its != nullptr)
      return its;
  // 3. Whether the builder has a grid and a history for it.
  const Shape s(a, number);
  if (s.nx == 0 || s.ny == 0) return "board.size_m";
  if (s.most_i >= s.nx || s.most_j >= s.ny) return "function";
  if (s.length == 0) return "frequencies";
  return nullptr;
}

// ===========================================================================================================
// A thread's scratch
// ===========================================================================================================

/// For gather(): four rows of cells.
struct MicBand::Gather {
  float* history[4];  ///< [cell][length + kOver]: real and imaginary parts of the signal, or of the pressure;
                      ///< and of the motion, if the kind has a curve for each
  MicCover cover;     ///< [cells], as are the next four
  float* when;        ///< where in the history an arrival's bump begins
  float *re, *im;     ///< its strength, turned down by the middle of the band
  float* along;       ///< the cosine between its way and the microphone's aim
  float* spectrum[4];  ///< [bin][8]: as `history`, for eight cells
  float* work;         ///< for the transforms
  float* lines;        ///< [4 rows][four frequencies][cell][8]
  float* sums;         ///< [4 rows][half waves across, and 0][8]
  std::size_t bytes;   ///< all of it

  /// Cuts `space`; a null pointer only counts the bytes.
  Gather(const MicBand& b, std::byte* space) noexcept {
    Carver c(space);
    const auto cells = static_cast<std::size_t>(b.ny_), length = static_cast<std::size_t>(b.length_ + kOver);
    const auto fours = static_cast<std::size_t>((b.frequencies_ + kTogether - 1) / kTogether);
    for (float*& h : history) h = c.take<float>(cells * length);
    cover.share = c.take<float>(cells), cover.off_x = c.take<float>(cells),
    cover.off_y = c.take<float>(cells);
    when = c.take<float>(cells), re = c.take<float>(cells), im = c.take<float>(cells);
    along = c.take<float>(cells);
    for (float*& s : spectrum) s = c.take<float>(length * 8);
    work = c.take<float>(std::max(4 * static_cast<std::size_t>(b.length_) * 8, SineSums::work(b.ny_)));
    lines = c.take<float>(kTogether * fours * cells * 8);
    sums = c.take<float>(kTogether * static_cast<std::size_t>(b.most_j_ + 1) * 8);
    bytes = c.used();
  }
};

/// For answer(): four frequencies.
struct MicBand::Answer {
  float* waves;                          ///< [half waves across, less 1][half waves along, and 0][4]{re, im}
  float *re[kTogether], *im[kTogether];  ///< [wave of the group, and eight more]: F_n at each frequency
  float* energy;                         ///< [the same]: for choose()
  std::uint16_t* column;                 ///< and what it chooses
  std::int16_t* number;                  ///< twice as many
  float* work;                           ///< for the sums over sines
  std::size_t bytes;                     ///< all of it

  /// Cuts `space`; a null pointer only counts the bytes.
  Answer(const MicBand& b, std::byte* space) noexcept {
    Carver c(space);
    const auto wide = static_cast<std::size_t>(b.widest_) + 8;
    waves = c.take<float>(static_cast<std::size_t>(b.most_j_) * static_cast<std::size_t>(b.most_i_ + 1) * 8);
    for (int f = 0; f < kTogether; ++f) re[f] = c.take<float>(wide), im[f] = c.take<float>(wide);
    energy = c.take<float>(wide);
    column = c.take<std::uint16_t>(wide), number = c.take<std::int16_t>(2 * wide);
    work = c.take<float>(SineSums::work(b.nx_));
    bytes = c.used();
  }
};

/// For back(): eight patterns.
struct MicBand::Back {
  float *re, *im;     ///< [bin][8]
  float* x;           ///< [sample][8]
  float* work;        ///< for the transform
  std::size_t bytes;  ///< all of it

  /// Cuts `space`; a null pointer only counts the bytes.
  Back(const MicBand& b, std::byte* space) noexcept {
    Carver c(space);
    const auto n = static_cast<std::size_t>(b.out_);
    re = c.take<float>((n / 2 + 1) * 8), im = c.take<float>((n / 2 + 1) * 8);
    x = c.take<float>(n * 8), work = c.take<float>(2 * n * 8);
    bytes = c.used();
  }
};

// ===========================================================================================================
// Plan time
// ===========================================================================================================

/// What init() fills in, for good.
struct MicBand::Tables {
  Group* group;          ///< [kind][groups of frequencies]
  Sums* sums;            ///< [groups of frequencies]
  std::int32_t* place;   ///< [kind][all groups' waves]: see Group
  std::int32_t* reach;   ///< [group][half waves across, less 1]: see Sums
  float *scale, *power;  ///< [kind][group][frequency][wave, filled up to eights]: see Group
  float* bump;           ///< [kBump + 1][8]
};

/// The one list of what the band takes from an arena: required_bytes() counts with it, init() takes with it,
/// so that the two cannot disagree.
MicBand::Tables MicBand::lay_out(Taker& taker, const Shape& s) noexcept {
  const auto choices = static_cast<std::size_t>(s.choices), across = static_cast<std::size_t>(s.most_j);
  const std::size_t fours = static_cast<std::size_t>(s.frequencies + kTogether - 1) / kTogether;
  const auto patterns = static_cast<std::size_t>(s.patterns);
  rows_ = taker.take<float>(fours * across * static_cast<std::size_t>(s.nx) * 8);
  sound_ = taker.take<float>(2 * static_cast<std::size_t>(s.frequencies) * patterns);
  time_ = taker.take<float>(static_cast<std::size_t>(s.out) * patterns);
  Tables t;
  t.group = taker.take<Group>(kKinds * choices);
  t.sums = taker.take<Sums>(choices);
  t.place = taker.take<std::int32_t>(s.waves);
  t.reach = taker.take<std::int32_t>(choices * across);
  t.scale = taker.take<float>(s.numbers), t.power = taker.take<float>(s.numbers);
  t.bump = taker.take<float>((kBump + 1) * 8);
  for (const int n : {2 * s.length, s.length, s.out, s.out / 2}) taker.add(RealFft<float>::required_bytes(n));
  taker.add(SineSums::required_bytes(s.nx) + SineSums::required_bytes(s.ny));
  return t;
}

/// lay_out() with a taker that takes nothing.
std::size_t MicBand::required_bytes(const ModeTable& file, int number, MicPulls pulls) noexcept {
  Taker count;
  MicBand().lay_out(count, Shape(Arrays(file, number, pulls), number));
  return count.bytes();
}

/// The patterns are a multiple of sixteen (missing()), so this is even. 0 for a file without the band, or
/// without this kind.
int MicBand::groups(const ModeTable& file, int number, bool along) noexcept {
  const TableArray patterns = array_of(file, number, kNames[along ? 1 : 0].patterns);
  return patterns.first == nullptr ? 0 : static_cast<int>(patterns.number(0)) / 8;
}

/// The lengths first, because the transforms' depend on them; then the memory; then what the tables hold.
Status MicBand::init(Arena& arena, const ModeTable& file, int number, MicPulls pulls) noexcept {
  if (number < 0 || number >= kBands || missing(file, number, pulls) != nullptr)
    return Status::invalid_argument;
  const Arrays a(file, number, pulls);
  const Shape s(a, number);
  take_sizes(a, s, number);

  Taker taker(arena);
  const Tables t = lay_out(taker, s);
  Status made = to_f_[0].init(arena, 2 * length_);
  if (made == Status::ok) made = to_f_[1].init(arena, length_);
  if (made == Status::ok) made = to_t_[0].init(arena, out_);
  if (made == Status::ok) made = to_t_[1].init(arena, out_ / 2);
  if (made == Status::ok) made = along_.init(arena, nx_);
  if (made == Status::ok) made = across_.init(arena, ny_);
  if (made != Status::ok) return made;
  if (arena.failed()) return Status::out_of_memory;

  take_groups(a, s, t);
  take_bumps(t);
  scratch_ =
      std::max({Gather(*this, nullptr).bytes, Answer(*this, nullptr).bytes, Back(*this, nullptr).bytes});
  begin(false);
  return Status::ok;
}

/// Everything that is one number.
void MicBand::take_sizes(const Arrays& a, const Shape& s, int number) noexcept {
  const auto band = static_cast<std::size_t>(number);
  first_ = static_cast<int>(a.first.number(0));
  frequencies_ = s.frequencies;
  window_s_ = a.window.number(0);
  nx_ = s.nx, ny_ = s.ny;
  dx_ = static_cast<float>(a.size.number(0) / nx_), dy_ = static_cast<float>(a.size.number(1) / ny_);
  length_ = s.length;
  middle_ = (first_ + frequencies_ / 2) / 2 * 2;
  taps_ = kTaps[band];
  out_ = s.out;
  most_i_ = s.most_i, most_j_ = s.most_j, widest_ = s.widest;
  groups_ = s.patterns / 8;
  share_[0] = static_cast<float>(std::pow(10.0, -0.1 * kShareDb[band]));
  share_[1] = static_cast<float>(std::pow(10.0, -0.1 * kMovingShareDb[band]));
  halves_ = number > 0;  // the lowest band is cheap, and stays as it is while the hand moves
  // An edge rings before and after a sound, the longer the narrower it is: for two periods of its width.
  const double narrower = std::min(a.edge.number(1) - a.edge.number(0), a.edge.number(3) - a.edge.number(2));
  ringing_ = static_cast<int>(std::lround(2.0 * kMicRate / narrower));
}

/// Barnett's rule for a bump of so many numbers and so much room beside the band, and a little under it.
double MicBand::sharpness() const noexcept {
  return kPi * taps_ * (1.0 - 0.5 * frequencies_ / length_) * 0.97;
}

/// Kind after kind, and in each of them group after group in the file's order. What a byte of B is worth
/// takes in all that is known beforehand: the file's step, the area of a cell, the band's edges, and the
/// bump's own spectrum, which is divided out.
void MicBand::take_groups(const Arrays& a, const Shape& s, const Tables& t) noexcept {
  const double edges[4] = {a.edge.number(0), a.edge.number(1), a.edge.number(2), a.edge.number(3)};
  const double cell_area = static_cast<double>(dx_) * static_cast<double>(dy_), beta = sharpness();
  for (int g = 0; g < s.choices; ++g) t.sums[g].reach = t.reach + static_cast<std::ptrdiff_t>(g) * most_j_;
  std::size_t before = 0, filled = 0;  // waves of the kind before this one; numbers of all groups before
  int first = 0;                       // groups of eight patterns of the kind before
  for (int k = 0; k < a.kinds; ++k) {
    const Arrays::Its& its = a.its[k];
    Group* const groups = t.group + static_cast<std::ptrdiff_t>(k) * s.choices;
    Kind& kind = kind_[k];
    kind.group = groups, kind.first = first, kind.groups = static_cast<int>(its.patterns.number(0)) / 8;
    first += kind.groups;
    const std::byte* bytes = its.answer.first;
    std::size_t wave = 0, entry = 0;  // counted over this kind's groups, as the file has them
    for (int g = 0; g < s.choices; ++g) {
      Group& group = groups[g];
      Sums& sums = t.sums[g];
      std::int32_t* const reach = t.reach + static_cast<std::ptrdiff_t>(g) * most_j_;
      group.waves = static_cast<int>(its.waves.number(static_cast<std::size_t>(g)));
      group.place = t.place + before + wave;
      for (int n = 0; n < group.waves; ++n, ++wave) {
        const int i = its.wave.byte(2 * wave), j = its.wave.byte(2 * wave + 1);
        t.place[before + wave] = (j - 1) * (most_i_ + 1) + i;
        reach[j - 1] = std::max(reach[j - 1], i);
        sums.across = std::max(sums.across, j);
      }
      group.answer = bytes;
      group.scale = t.scale + filled, group.power = t.power + filled;
      for (int f = g * kGroup; f < g * kGroup + s.frequencies_of(g); ++f) {
        const double hz = frequency_hz(f);
        const double fade = fade_in(hz, edges[0], edges[1]) * (1.0 - fade_in(hz, edges[2], edges[3]));
        const double turns = static_cast<double>(first_ + f - middle_) / length_;
        const double worth = cell_area * fade / bump_spectrum(turns, taps_, beta);
        for (std::size_t n = 0; n < static_cast<std::size_t>(group.waves); ++n, ++entry) {
          t.scale[filled + n] =
              static_cast<float>(its.step.number(entry / its.step.cols, entry % its.step.cols) * worth);
          t.power[filled + n] =
              static_cast<float>(its.power.number(entry / its.power.cols, entry % its.power.cols));
        }
        filled += static_cast<std::size_t>((group.waves + 7) / 8 * 8);
        bytes += static_cast<std::size_t>(kind.groups / 2) * static_cast<std::size_t>(group.waves) *
                 Tiles8::kColumn;
      }
    }
    before += wave;
  }
  sums_ = t.sums;
}

/// Row i is the bump whose first number lies i / kBump of a step behind its left end.
void MicBand::take_bumps(const Tables& t) noexcept {
  const double beta = sharpness();
  for (std::size_t i = 0; i <= kBump; ++i)
    for (int m = 0; m < taps_; ++m) {
      const double from = m - 0.5 * taps_ + static_cast<double>(i) / kBump;
      t.bump[8 * i + static_cast<std::size_t>(m)] = static_cast<float>(bump_at(2.0 * from / taps_, beta));
    }
  bump_ = t.bump;
}

// ===========================================================================================================
// Four rows of cells: arrivals, histories, frequencies, and the sums across the board
// ===========================================================================================================

/// Every second frequency means half the window and half the histories: turn_ and used_ say so.
void MicBand::begin(bool moving) noexcept {
  moving_ = moving;
  every_ = moving && halves_ ? 2 : 1;
  used_ = (frequencies_ + every_ - 1) / every_;
  turn_ = out_ / every_;
}

/// Steps 1 and 2 of the overview for four rows of cells, one after the other, and the half of step 3 that
/// runs across the board, for the four together.
void MicBand::gather(int piece, const MicWays& ways, const MicShot& shot, int curves,
                     std::byte* scratch) noexcept {
  Gather s(*this, scratch);
  const std::ptrdiff_t a_line = static_cast<std::ptrdiff_t>(ny_) * 8, lines = answers() * a_line,
                       sums = (most_j_ + 1) * 8;
  for (int r = 0; r < kTogether; ++r)
    row_of_cells(kTogether * piece + r, ways, shot, curves, s, s.lines + r * lines);
  for (int b = 0; b < answers(); ++b) {
    const int across = sums_[b * kTogether * every_ / kGroup].across;
    for (int r = 0; r < kTogether; ++r)
      across_.run(s.lines + r * lines + b * a_line, s.sums + r * sums, across, s.work);
    // The four rows' sums side by side, where answer() reads a whole line of rows.
    float* to = rows_ + (static_cast<std::ptrdiff_t>(b) * most_j_ * nx_ + kTogether * piece) * 8;
    for (int j = 1; j <= across; ++j, to += static_cast<std::ptrdiff_t>(nx_) * 8)
      for (int r = 0; r < kTogether; ++r) Eight::load(s.sums + r * sums + 8 * j).store(to + 8 * r);
  }
}

/// Step 1, region after region, and step 2 for the row's cells, eight at a time. The lines come out in the
/// order in which SineSums wants them.
void MicBand::row_of_cells(int row, const MicWays& ways, const MicShot& shot, int curves, Gather& s,
                           float* lines) const noexcept {
  // A real kind weighs pressure and motion by curves of their own, so each has a history of its own.
  const bool apart = shot.curves != nullptr;
  const int sets = apart ? 2 : 1, length = length_ / every_;
  const std::size_t numbers = static_cast<std::size_t>(ny_) * static_cast<std::size_t>(length_ + kOver);
  for (int h = 0; h < 2 * sets; ++h) std::fill(s.history[h], s.history[h] + numbers, 0.0F);
  for (const MicRegion& region : ways.regions()) arrive(region, row, ways, shot, s);

  const float* const pressure[2] = {s.history[0], s.history[1]};
  const float* const motion[2] = {s.history[2], s.history[3]};
  // Where the band's first frequency lies in a history's transform: its middle is the bin 0, and what lies
  // under it stands at the end.
  const int first = ((first_ - middle_) / every_ + length) % length;
  for (int cell = 0; cell < ny_; cell += 8) {
    to_frequencies(pressure, cell, s.spectrum[0], s.spectrum[1], s.work);
    if (apart) to_frequencies(motion, cell, s.spectrum[2], s.spectrum[3], s.work);
    for (int b = 0, k = 0; b < answers(); ++b) {
      Eight x[8];  // four frequencies' real and imaginary parts, for eight cells; missing ones are zeros
      for (int i = 0; i < kTogether; ++i, ++k) {
        if (k >= used_) {
          x[2 * i] = x[2 * i + 1] = Eight::zero();
          continue;
        }
        const std::ptrdiff_t bin = static_cast<std::ptrdiff_t>((first + k) % length) * 8;
        const Eight re = Eight::load(s.spectrum[0] + bin), im = Eight::load(s.spectrum[1] + bin);
        if (!apart) {
          x[2 * i] = re, x[2 * i + 1] = im;
          continue;
        }
        const float* const q = shot.curves + 4 * static_cast<std::ptrdiff_t>(curves + k * every_);
        const Eight ar = Eight::of(q[0]), ai = Eight::of(q[1]), br = Eight::of(q[2]), bi = Eight::of(q[3]);
        const Eight vr = Eight::load(s.spectrum[2] + bin), vi = Eight::load(s.spectrum[3] + bin);
        x[2 * i] = (ar * re - ai * im) - (br * vr - bi * vi);  // A p - B u
        x[2 * i + 1] = (ar * im + ai * re) - (br * vi + bi * vr);
      }
      rows_to_columns(x);
      float* const to = lines + (static_cast<std::ptrdiff_t>(b) * ny_ + cell) * 8;
      for (int i = 0; i < 8; ++i) x[i].store(to + 8 * i);
    }
  }
}

namespace {

/// Adds a bump times `size` to a history at p. Bumps of up to four numbers take half a vector, others a
/// whole.
template <bool Short>
BDSM_ALWAYS_INLINE void add_bump(float* p, float size, Eight bump) noexcept {
  using Half = Eight::Half;
  store(p, fmadd(Half::broadcast(size), bump.low, Half::load(p)));
  if constexpr (!Short) store(p + 4, fmadd(Half::broadcast(size), bump.high, Half::load(p + 4)));
}

/// Writes the arrivals first .. last - 1 of a row into its cells' histories, `length` numbers long and
/// `stride` apart.
template <bool Short, bool Apart>
void write_bumps(float* const (&history)[4], const float* bumps, const float* share, const float* when,
                 const float* re, const float* im, const float* along, int first, int last, int length,
                 int stride, int taps) noexcept {
  const float end = static_cast<float>(length - taps);
  for (int cell = first; cell < last; ++cell) {
    const float t = when[cell];
    if (!(share[cell] > 0.0F) || t >= end) continue;  // nothing arrives, or after the window
    // The first number at or after t, and how far after: that says which bump of the table.
    const float at = std::ceil(t), u = (at - t) * static_cast<float>(kBump);
    const int step = static_cast<int>(u);
    int k = static_cast<int>(at);
    if (k < 0) k += length;  // just before the window: the end is its neighbor
    const Eight low = Eight::load(bumps + 8 * step), high = Eight::load(bumps + 8 * step + 8);
    const Eight bump = fmadd(Eight::of(u - static_cast<float>(step)), high - low, low);
    const std::ptrdiff_t place = static_cast<std::ptrdiff_t>(cell) * stride + k;
    add_bump<Short>(history[0] + place, re[cell], bump);
    add_bump<Short>(history[1] + place, im[cell], bump);
    if constexpr (Apart) {
      add_bump<Short>(history[2] + place, along[cell] * re[cell], bump);
      add_bump<Short>(history[3] + place, along[cell] * im[cell], bump);
    }
  }
}

}  // namespace

/// First what arrives where, for eight cells at a time; then into the histories, one cell after the other,
/// because each writes to another place.
void MicBand::arrive(const MicRegion& region, int row, const MicWays& ways, const MicShot& shot,
                     Gather& s) const noexcept {
  ways.cover(region, row, dx_, dy_, ny_, s.cover);
  const int first = s.cover.first, last = s.cover.last;
  if (first >= last) return;
  const bool apart = shot.curves != nullptr;
  // 1. The way from the eye to the middle of what is covered of a cell, when its sound arrives, and how
  // strong.
  const double rate = length_ / window_s_;  // numbers of a history for each second
  const double begin_s = shot.first_s - static_cast<double>(kLead) / kMicRate;  // the window's beginning
  const Eight per_meter = Eight::of(static_cast<float>(rate / shot.sound_m_s));
  const Eight begin = Eight::of(static_cast<float>(begin_s * rate));
  const Eight half_bump = Eight::of(0.5F * static_cast<float>(taps_));
  const Eight turns = Eight::of(static_cast<float>(middle_) / static_cast<float>(length_));
  const Eight loss = Eight::of(static_cast<float>(-shot.absorb_per_m));
  const Eight straight = Eight::of(static_cast<float>(shot.straight_m));
  const Eight size = Eight::of(region.side * static_cast<float>(0.5 / kPi));
  const Eight pressure = Eight::of(static_cast<float>(shot.pressure));
  const Eight motion = Eight::of(static_cast<float>(shot.motion));
  const Eight dx = Eight::of(dx_), dy = Eight::of(dy_);
  const Eight ex = Eight::of(static_cast<float>(region.eye.x - (row + 0.5) * static_cast<double>(dx_)));
  const Eight ey = Eight::of(static_cast<float>(region.eye.y - 0.5 * static_cast<double>(dy_)));
  const Eight ez = Eight::of(static_cast<float>(region.eye.z));
  const Eight ax = Eight::of(static_cast<float>(region.aim.x)),
              ay = Eight::of(static_cast<float>(region.aim.y)),
              az = Eight::of(static_cast<float>(region.aim.z));
  constexpr float kCount[8] = {0, 1, 2, 3, 4, 5, 6, 7};
  const Eight count = Eight::load(kCount), one = Eight::of(1.0F);
  for (int cell = first / 8 * 8; cell < last; cell += 8) {
    const Eight j = Eight::of(static_cast<float>(cell)) + count;
    const Eight x = fmadd(-dx, Eight::load(s.cover.off_x + cell), ex);  // from the cell to the eye
    const Eight y = fmadd(-dy, j + Eight::load(s.cover.off_y + cell), ey);
    const Eight way = root(fmadd(x, x, fmadd(y, y, ez * ez))), v = one / way;
    const Eight along = fmadd(x, ax, fmadd(y, ay, ez * az)) * v;
    Eight a = size * v * exponential(loss * (way - straight)) * Eight::load(s.cover.share + cell);
    if (!apart) a = a * (pressure - motion * along);
    const Eight t = fmadd(way, per_meter, -begin);
    Eight sine, cosine;
    sine_and_cosine(turns * t, sine, cosine);
    (a * cosine).store(s.re + cell);
    (-(a * sine)).store(s.im + cell);
    along.store(s.along + cell);
    (t - half_bump).store(s.when + cell);
  }
  // 2. Into the histories.
  const auto write = [&](auto short_bumps, auto its_apart) noexcept {
    write_bumps<short_bumps.value, its_apart.value>(s.history, bump_, s.cover.share, s.when, s.re, s.im,
                                                    s.along, first, last, length_ / every_, length_ + kOver,
                                                    taps_);
  };
  using Yes = std::true_type;
  using No = std::false_type;
  if (taps_ <= 4 && !apart) write(Yes{}, No{});
  if (taps_ <= 4 && apart) write(Yes{}, Yes{});
  if (taps_ > 4 && !apart) write(No{}, No{});
  if (taps_ > 4 && apart) write(No{}, Yes{});
}

/// Eight histories turned on their side, so that one transform does them all.
void MicBand::to_frequencies(const float* const (&from)[2], int cell, float* re, float* im,
                             float* work) const noexcept {
  const int length = length_ / every_;
  const std::ptrdiff_t apart = length_ + kOver;
  float* const to[2] = {re, im};
  for (int part = 0; part < 2; ++part) {
    const float* const history = from[part] + cell * apart;
    // Eight cells' histories side by side, eight numbers of them at a time.
    for (int k = 0; k < length + kOver; k += 8) {
      Eight x[8];
      for (int c = 0; c < 8; ++c) x[c] = Eight::load(history + c * apart + k);
      rows_to_columns(x);
      // What ran over the end belongs to the beginning.
      if (k < length)
        for (int i = 0; i < 8; ++i) x[i].store(to[part] + 8 * (k + i));
      else
        for (int i = 0; i < 8; ++i) (Eight::load(to[part] + 8 * i) + x[i]).store(to[part] + 8 * i);
    }
  }
  to_f_[every_ - 1].complex(re, im, work);
}

// ===========================================================================================================
// Four frequencies: the sums along the board, and what the patterns make of its waves
// ===========================================================================================================

/// The other half of step 3, along the board: for each number of half waves across, the sums that some wave
/// needs, so F_n for all waves of both kinds. Then step 4 for each kind.
void MicBand::answer(int piece, std::byte* scratch) noexcept {
  Answer s(*this, scratch);
  const Sums& sums = sums_[piece * kTogether * every_ / kGroup];
  const float* rows = rows_ + static_cast<std::ptrdiff_t>(piece) * most_j_ * nx_ * 8;
  for (int j = 0; j < sums.across; ++j)
    if (sums.reach[j] > 0)
      along_.run(rows + static_cast<std::ptrdiff_t>(j) * nx_ * 8,
                 s.waves + static_cast<std::ptrdiff_t>(j) * (most_i_ + 1) * 8, sums.reach[j], s.work);
  for (const Kind& kind : kind_)
    if (kind.groups > 0) sum_over_waves(kind, piece, s);
}

/// The kind's waves are picked from the sums first, because the file's answers stand in their order.
void MicBand::sum_over_waves(const Kind& kind, int piece, Answer& s) noexcept {
  const Group& g = kind.group[piece * kTogether * every_ / kGroup];
  // 1. Its waves in the file's order, each frequency by itself.
  for (int n = 0; n < g.waves; n += 8) {
    Eight x[8];
    for (int i = 0; i < 8; ++i)
      x[i] = n + i < g.waves ? Eight::load(s.waves + 8 * static_cast<std::ptrdiff_t>(g.place[n + i]))
                             : Eight::zero();
    rows_to_columns(x);
    for (int f = 0; f < kTogether; ++f) x[2 * f].store(s.re[f] + n), x[2 * f + 1].store(s.im[f] + n);
  }
  // 2. The sum over those waves that count here.
  const int tiles = kind.groups / 2;
  const std::ptrdiff_t filled = (g.waves + 7) / 8 * 8;
  for (int f = 0; f < kTogether && kTogether * piece + f < used_; ++f) {
    const int k = kTogether * piece + f, m = k * every_ % kGroup;  // its number in the group
    Chosen chosen{s.column, s.number, 0, 0.0F};
    choose(s.re[f], s.im[f], g.power + m * filled, g.scale + m * filled, g.waves, share_[moving_ ? 1 : 0],
           s.energy, chosen);
    const Tiles8 its{g.answer + static_cast<std::size_t>(m) * static_cast<std::size_t>(tiles) *
                                    static_cast<std::size_t>(g.waves) * Tiles8::kColumn,
                     tiles, g.waves};
    float* const to = sound_ + (2 * static_cast<std::ptrdiff_t>(k) * groups_ + kind.first) * 8;
    multiply(its, chosen, to, to + static_cast<std::ptrdiff_t>(groups_) * 8);
  }
}

// ===========================================================================================================
// Eight patterns: back into time
// ===========================================================================================================

/// Step 5. Bins that the band does not have are zeros.
void MicBand::back(int piece, std::byte* scratch) noexcept {
  Back s(*this, scratch);
  const std::ptrdiff_t bins = turn_ / 2 + 1, apart = static_cast<std::ptrdiff_t>(groups_) * 8;
  std::fill(s.re, s.re + 8 * bins, 0.0F), std::fill(s.im, s.im + 8 * bins, 0.0F);
  for (int k = 0; k < used_; ++k) {
    const float* const from = sound_ + 2 * static_cast<std::ptrdiff_t>(k) * apart + 8 * piece;
    const std::ptrdiff_t bin = static_cast<std::ptrdiff_t>(first_ / every_ + k) * 8;
    Eight::load(from).store(s.re + bin), Eight::load(from + apart).store(s.im + bin);
  }
  to_t_[every_ - 1].inverse(s.re, s.im, s.x, s.work);
  for (int t = 0; t < turn_; ++t)
    Eight::load(s.x + 8 * static_cast<std::ptrdiff_t>(t)).store(time_ + t * apart + 8 * piece);
}

}  // namespace bdsm::output
