// -- Output / MicBuilder: the request, the phases, and the sum of all parts ---------------------------------
// OBJECT:    what mic_builder.hpp puts together from the ways, the bands, the grids and the tables.
// INVARIANT: that header's.
// ENFORCED:  that header's.
// SEE:       mic_builder.hpp (the phases).

#include "bdsm/output/mic_builder.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "bdsm/output/mic_vector.hpp"

namespace bdsm::output {

namespace {

constexpr double kPi = 3.14159265358979323846;

/// The response rises over so many samples before the first sound: the bands' edges ring a little ahead of
/// it, and a table holds no more than MicTables::kOnset of it.
constexpr int kRise = MicTables::kOnset;
/// The air's loss is counted from the way to this far inside the edges of the board's rectangle [m]: free air
/// has next to none, and what is measured as loss is that of the walls that a longer way touches.
constexpr double kInside = 0.3;

/// Whether x is a whole number from least to most.
bool whole(double x, double least, double most) noexcept {
  return x >= least && x <= most && x == std::floor(x);
}

/// The nearest point to p on a convex polygon that lies in the plane of `wall`: straight across to the plane
/// if that is inside, on the same side of all edges; if not, the nearest one of the edges' points.
Vec3 nearest_on(const Polygon& a, const Wall& wall, Vec3 p) noexcept {
  const Vec3 across = p - dot(p - wall.point, wall.normal) * wall.normal;
  bool left = true, right = true;
  Vec3 best = across;
  double least = 1e300;
  for (int i = 0; i < a.corners; ++i) {
    const Vec3 from = a.corner[i], edge = a.corner[i + 1 < a.corners ? i + 1 : 0] - from;
    const double side = dot(cross(edge, across - from), wall.normal);
    left = left && side >= 0.0, right = right && side <= 0.0;
    const double part = std::clamp(dot(p - from, edge) / std::max(dot(edge, edge), 1e-18), 0.0, 1.0);
    const Vec3 at = from + part * edge;
    const double far = dot(p - at, p - at);
    if (far < least) least = far, best = at;
  }
  return left || right ? across : best;
}

/// The nearest point to p on a wall: on that of its pieces which comes nearest.
Vec3 nearest_on(const MicWays& ways, const Wall& wall, Vec3 p) noexcept {
  Vec3 best;
  double least = 1e300;
  for (const Polygon& piece : ways.pieces(wall)) {
    const Vec3 at = nearest_on(piece, wall, p);
    const double far = dot(p - at, p - at);
    if (far < least) least = far, best = at;
  }
  return best;
}

}  // namespace

/// In the order of MicKind.
const char* curves_of(MicKind kind) noexcept {
  constexpr const char* kNames[kMicKinds] = {
      nullptr,           "kind.small_omni",     "kind.wide_cardioid",  "kind.small_cardioid",
      "kind.large_omni", "kind.large_cardioid", "kind.large_figure_8", "kind.ribbon",
      "kind.moving_coil"};
  return kNames[static_cast<std::size_t>(kind)];
}

// ===========================================================================================================
// Plan time
// ===========================================================================================================

namespace {

/// Number i of an array, or 0 if there is no such array. missing() has asked for each before; this keeps a
/// file that nobody has asked about from being read where it has nothing.
double number_of(const ModeTable& file, const char* name, std::size_t i = 0) noexcept {
  const TableArray a = file.find(name);
  return a.first == nullptr ? 0.0 : a.number(i);
}

/// The frequencies of all bands and grids that are there, from files in which nothing is amiss. A band or a
/// grid that the files have not may have left an array behind, which nobody has looked at: it does not count.
std::size_t all_frequencies(const ModeTable& board, const ModeTable& air) noexcept {
  constexpr const char* kBand[MicBand::kBands] = {"band0.frequencies", "band1.frequencies",
                                                  "band2.frequencies"};
  constexpr const char* kGrid[MicLow::kGrids] = {"air0.frequency", "air1.frequency", "air2.frequency"};
  std::size_t n = 0;
  for (int b = 0; b < MicBand::kBands; ++b)
    if (MicBand::there(board, b)) n += static_cast<std::size_t>(number_of(board, kBand[b]));
  for (int g = 0; g < MicLow::kGrids; ++g)
    if (MicLow::there(air, g)) n += air.find(kGrid[g]).rows;
  return n;
}

/// The name of the first array that is missing or does not fit when a board has an outline, or when only one
/// of the files knows of it; null if there is none, and for a board without one. Whether the numbers make
/// polygons is for MicWays to say.
const char* missing_outline(const ModeTable& board, const ModeTable& air, std::size_t walls) noexcept {
  const TableArray line = board.find("board.outline_m"), cut = air.find("wall.cut");
  if (line.first == nullptr) return cut.first == nullptr ? nullptr : "board.outline_m";
  if (!line.is(line.rows, 2) || line.rows < 3 || line.rows > 1 << 16 || !line.within(kMicMost))
    return "board.outline_m";
  if (!cut.is(walls, 1) || !cut.within(1.0)) return "wall.cut";
  const TableArray corners = air.find("outline.corners"), corner = air.find("outline.corner"),
                   bites = air.find("outline.bites");
  if (!corners.is(corners.rows, 1) || corners.rows > MicWays::kMostParts + 1) return "outline.corners";
  if (!corner.is(corner.rows, 2) || corner.rows > corners.rows * MicWays::kMostCorners ||
      !corner.within(kMicMost))
    return "outline.corner";
  if (!bites.is(1, 1) || !whole(bites.number(0), 0.0, MicWays::kMostParts)) return "outline.bites";
  return nullptr;
}

}  // namespace

/// The two files against each other first; then each part asks for its own arrays; then what the builder
/// itself reads.
const char* MicBuilder::missing(const ModeTable& board, const ModeTable& air, MicPulls pulls) noexcept {
  // 1. Two files of one kind, for one board.
  for (const ModeTable* const file : {&board, &air}) {
    const TableArray version = file->find("microphones.version");
    if (!version.is(1, 1) || version.number(0) != 1.0) return "microphones.version";
  }
  const TableArray one = board.find("microphones.board"), other = air.find("microphones.board");
  if (one.first == nullptr || one.numbers || other.first == nullptr || other.numbers ||
      one.size() != other.size() || std::memcmp(one.first, other.first, one.size()) != 0)
    return "microphones.board";
  const TableArray size = board.find("board.size_m"), its = air.find("board.size_m");
  if (!size.is(2, 1) || !its.is(2, 1) || size.number(0) != its.number(0) || size.number(1) != its.number(1))
    return "board.size_m";
  // 2. The parts. From 1.7 kHz on it is the first band or the third grid: with both the sound would be there
  //    twice.
  const bool band = MicBand::there(board, 0), grid = MicLow::there(air, MicLow::kGrids - 1);
  if (band && grid) return "air2.step_hz";
  for (int b = 0; b < MicBand::kBands; ++b)
    if (b > 0 || !grid)
      if (const char* const name = MicBand::missing(board, b, pulls)) return name;
  const MicModes modes(board, pulls);
  if (const char* const name = modes.missing()) return name;
  for (int g = 0; g < MicLow::kGrids; ++g)
    if (g < MicLow::kGrids - 1 || grid)
      if (const char* const name = MicLow::missing(air, modes, g)) return name;
  if (const char* const name = MicOrder::missing(board, pulls)) return name;
  // 3. The air, and the walls: wall 0 is the board, with its corner where the frame begins.
  const TableArray sound = air.find("air.sound_m_s"), loss = air.find("air.absorb_per_m");
  if (!sound.is(1, 1) || !(sound.number(0) > 100.0 && sound.number(0) < 1000.0)) return "air.sound_m_s";
  if (!loss.is(1, 1) || !(loss.number(0) >= 0.0 && loss.number(0) < 0.2)) return "air.absorb_per_m";
  const TableArray walls = air.find("wall.corner");
  if (!walls.is(walls.rows, 9) || walls.rows == 0 || walls.rows > MicWays::kMostWalls ||
      !walls.within(kMicMost))
    return "wall.corner";
  const double first[9] = {0.0, 0.0, 0.0, size.number(0), 0.0, 0.0, 0.0, size.number(1), 0.0};
  for (std::size_t i = 0; i < 9; ++i)
    if (std::abs(walls.number(0, i) - first[i]) > 1e-9) return "wall.corner";
  if (const char* const name = missing_outline(board, air, walls.rows)) return name;
  // 4. The kinds that are there.
  const std::size_t frequencies = all_frequencies(board, air);
  for (int k = 1; k < kMicKinds; ++k) {
    const char* const name = curves_of(static_cast<MicKind>(k));
    const TableArray curves = air.find(name);
    if (curves.first != nullptr && (!curves.is(frequencies, 4) || !curves.within(kMicMost))) return name;
  }
  return nullptr;
}

/// What init() fills in, for good.
struct MicBuilder::Tables {
  double* walls;                         ///< [walls][9]
  double *cut, *corners, *corner;        ///< MicOutline's: [walls], [polygons], [all their corners][2]
  std::array<float*, kMicKinds> curves;  ///< [frequency][4] for each kind but the ideal one
};

/// Asks samples_, groups_ and modes_, which have to be known before.
MicBuilder::Tables MicBuilder::lay_out(Taker& taker, std::size_t frequencies) noexcept {
  Tables t{};
  t.walls = taker.take<double>(MicWays::kMostWalls * 9);
  t.cut = taker.take<double>(MicWays::kMostWalls);
  t.corners = taker.take<double>(MicWays::kMostParts + 1);
  t.corner = taker.take<double>((MicWays::kMostParts + 1) * Polygon::kMost * 2);
  for (std::size_t k = 1; k < t.curves.size(); ++k) t.curves[k] = taker.take<float>(4 * frequencies);
  response_ =
      taker.take<float>(static_cast<std::size_t>(MicResponse::kBefore + samples_ + MicResponse::kBehind) *
                        static_cast<std::size_t>(groups_) * 8);
  ringing_ = taker.take<std::complex<double>>(static_cast<std::size_t>(modes_));
  return t;
}

/// Each part's own count, and lay_out() with a taker that takes nothing, on a builder that knows only what
/// lay_out() asks for.
std::size_t MicBuilder::required_bytes(const ModeTable& board, const ModeTable& air, const MicPlan& plan,
                                       MicPulls pulls) noexcept {
  const MicModes modes(board, pulls);
  MicBuilder b;
  b.samples_ = MicTables::samples(plan), b.modes_ = modes.modes();
  int others = modes.others(), along = modes.groups() - others;
  Taker count;
  count.add(MicWays::required_bytes() + MicTables::required_bytes(plan, modes));
  for (int n = 0; n < MicBand::kBands; ++n) {
    if (!MicBand::there(board, n)) continue;
    count.add(MicBand::required_bytes(board, n, pulls));
    others = std::max(others, MicBand::groups(board, n, false));
    if (modes.both) along = std::max(along, MicBand::groups(board, n, true));
  }
  b.groups_ = others + along;
  for (int n = 0; n < MicLow::kGrids; ++n)
    if (MicLow::there(air, n)) count.add(MicLow::required_bytes(air, modes, n, b.samples_));
  b.lay_out(count, all_frequencies(board, air));
  return count.bytes();
}

/// plan_ comes last: until then ready() says no.
Status MicBuilder::init(Arena& arena, const ModeTable& board, const ModeTable& air, const MicPlan& plan,
                        MicPulls pulls) noexcept {
  plan_ = nullptr;
  if (!plan.ready() || missing(board, air, pulls) != nullptr) return Status::invalid_argument;
  // The row of two kinds holds only for a plan with the same numbers.
  if (pulls == MicPulls::three && plan.spec().patterns != patterns(board, pulls))
    return Status::invalid_argument;
  Status made = take_parts(arena, board, air, plan, pulls);
  if (made != Status::ok) return made;
  const std::size_t frequencies = all_frequencies(board, air);
  Taker taker(arena);
  const Tables t = lay_out(taker, frequencies);
  if (arena.failed()) return Status::out_of_memory;
  made = take_air(arena, air, t, frequencies);
  if (made != Status::ok) return made;
  long_m_ = number_of(board, "board.size_m", 0), wide_m_ = number_of(board, "board.size_m", 1);
  outline_ = board.find("board.outline_m");
  plan_ = &plan;
  return Status::ok;
}

/// On the way it learns how many patterns the response has, how much scratch a piece may need, and where each
/// part's frequencies begin in a kind's curves. A part that the files have not stays empty, whatever the
/// builder held before.
Status MicBuilder::take_parts(Arena& arena, const ModeTable& board, const ModeTable& air, const MicPlan& plan,
                              MicPulls pulls) noexcept {
  const MicModes modes(board, pulls);
  samples_ = MicTables::samples(plan), modes_ = modes.modes(), others_ = modes.others();
  int along = modes.groups() - others_;
  Status made = tables_.init(arena, plan, modes, MicOrder(board, pulls));
  scratch_ = tables_.scratch();
  curve_[0] = 0;
  for (int n = 0; n < MicBand::kBands && made == Status::ok; ++n) {
    MicBand& band = band_[static_cast<std::size_t>(n)];
    band = MicBand{};
    if (MicBand::there(board, n)) made = band.init(arena, board, n, pulls);
    others_ = std::max(others_, band.others()), along = std::max(along, band.groups() - band.others());
    scratch_ = std::max(scratch_, band.scratch());
    curve_[static_cast<std::size_t>(n) + 1] = curve_[static_cast<std::size_t>(n)] + band.frequencies();
  }
  groups_ = others_ + along;
  for (int n = 0; n < MicLow::kGrids && made == Status::ok; ++n) {
    MicLow& low = low_[static_cast<std::size_t>(n)];
    low = MicLow{};
    if (MicLow::there(air, n)) made = low.init(arena, air, modes, n, samples_);
    scratch_ = std::max(scratch_, low.scratch());
    const auto part = static_cast<std::size_t>(MicBand::kBands + n);
    curve_[part + 1] = curve_[part] + low.frequencies();
  }
  return made;
}

/// Copies: the walls because MicWays wants them in a row, the curves because the bands read floats.
Status MicBuilder::take_air(Arena& arena, const ModeTable& air, const Tables& t,
                            std::size_t frequencies) noexcept {
  const TableArray walls = air.find("wall.corner");
  for (std::size_t i = 0; i < walls.size(); ++i) t.walls[i] = walls.number(i / 9, i % 9);
  for (std::size_t k = 1; k < t.curves.size(); ++k) {
    const TableArray curves = air.find(curves_of(static_cast<MicKind>(k)));
    curves_[k] = curves.first == nullptr ? nullptr : t.curves[k];
    if (curves.first != nullptr)
      for (std::size_t i = 0; i < 4 * frequencies; ++i)
        t.curves[k][i] = static_cast<float>(curves.number(i / 4, i % 4));
  }
  sound_m_s_ = number_of(air, "air.sound_m_s"), absorb_per_m_ = number_of(air, "air.absorb_per_m");
  floor_m_ = number_of(air, "air.floor_m");
  MicOutline outline;
  const auto copy = [](const TableArray& from, double* to) noexcept {
    for (std::size_t i = 0; i < from.size(); ++i) to[i] = from.number(i / from.cols, i % from.cols);
    return std::span<const double>(to, from.size());
  };
  if (const TableArray cut = air.find("wall.cut"); cut.first != nullptr) {
    outline.cut = copy(cut, t.cut);
    outline.corners = copy(air.find("outline.corners"), t.corners);
    outline.corner = copy(air.find("outline.corner"), t.corner);
    outline.bites = static_cast<int>(number_of(air, "outline.bites"));
  }
  return ways_.init(arena, {t.walls, walls.size()}, outline);
}

// ===========================================================================================================
// The request
// ===========================================================================================================

/// The board is the first wall.
Vec3 MicBuilder::on_board(Vec3 p) const noexcept { return nearest_on(ways_, ways_.walls()[0], p); }

/// First into the room around the piano; then off the strings and off every wall that is too near, again and
/// again until nothing moves it any more.
Vec3 MicBuilder::allowed(Vec3 place) const noexcept {
  const auto inside = [&](Vec3 p) noexcept {
    return Vec3{std::clamp(p.x, -kFar, long_m_ + kFar), std::clamp(p.y, -kFar, wide_m_ + kFar),
                std::clamp(p.z, floor_m_ + kNear, kHigh)};
  };
  Vec3 p = inside(place);
  // Pushed off one wall it may come too near to another, so it is looked at again. A few turns settle it in
  // every corner of a piano; in one that is too narrow it stays where the last turn has put it.
  constexpr int kTurns = 24;
  for (int turn = 0; turn < kTurns; ++turn) {
    bool stays = true;
    const Vec3 below{p.x, p.y, 0.0};
    if (p.z > -kNear && p.z < kOverBoard && on_board(below) == below) {
      p.z = p.z >= 0.0 ? kOverBoard : -kNear;  // over the strings, or under the board
      stays = false;
    }
    for (const Wall& wall : ways_.walls()) {
      const Vec3 at = nearest_on(ways_, wall, p), off = p - at;
      const double far = length(off);
      if (far >= kNear * (1.0 - 1e-9)) continue;
      p = at + (kNear / std::max(far, 1e-12)) * (far > 1e-9 ? off : 1e-12 * wall.normal);
      stays = false;
    }
    p = inside(p);
    if (stays) break;
  }
  return p;
}

/// The request as the parts want it, and when the first sound comes.
void MicBuilder::begin(const MicRequest& request, std::span<double> table) noexcept {
  table_ = table;
  MicShot& s = shot_;
  s = MicShot{};
  s.place = allowed(request.place);
  const double size = length(request.aim);
  s.aim = size > 0.0 ? (1.0 / size) * request.aim : Vec3{0.0, 0.0, -1.0};
  s.pressure = std::clamp(request.pressure, 0.0, 1.0), s.motion = 1.0 - s.pressure;
  s.curves = curves_[static_cast<std::size_t>(request.kind)];
  s.moving = request.moving;
  s.sound_m_s = sound_m_s_, s.absorb_per_m = absorb_per_m_;
  // The first sound comes from the nearest point of the board. At rest its way is made a whole number of the
  // filters' samples, and the rest of a sample stays in the table.
  const double rate = plan_->spec().sample_rate;
  way_ = length(s.place - on_board(s.place)) / sound_m_s_ * rate;
  if (!request.moving) way_ = std::floor(way_);
  s.first_s = way_ / rate;
  const auto inside = [](double x, double side) noexcept {
    const double edge = std::min(kInside, 0.5 * side);  // a side shorter than two edges has only its middle
    return std::clamp(x, edge, side - edge);
  };
  const Vec3 inner{inside(s.place.x, long_m_), inside(s.place.y, wide_m_), 0.0};
  s.straight_m = length(s.place - on_board(inner));
  for (MicBand& band : band_) band.begin(s.moving);
}

/// The loop of the overview.
double MicBuilder::build(const MicRequest& request, std::span<double> table, std::byte* scratch) noexcept {
  begin(request, table);
  for (int phase = 0; phase < kPhases; ++phase)
    for (int i = 0; i < pieces(phase); ++i) piece(phase, i, scratch);
  return delay();
}

// ===========================================================================================================
// The phases
// ===========================================================================================================

/// The bands' pieces first, then the grids'.
int MicBuilder::pieces(int phase) const noexcept {
  int n = 0;
  switch (phase) {
    case 0:
      return 1;
    case 1:
      for (const MicBand& band : band_) n += band.gathers();
      for (const MicLow& low : low_) n += low.hears();
      return n;
    case 2:
      for (const MicBand& band : band_) n += band.answers();
      for (const MicLow& low : low_) n += low.rings();
      return n;
    case 3:
      for (const MicBand& band : band_) n += band.backs();
      for (const MicLow& low : low_) n += low.joins();
      return n;
    case 4:
      return (MicResponse::kBefore + samples_ + kStretch - 1) / kStretch;
    default:
      return tables_.pieces();
  }
}

/// Finds whose piece it is, in the order in which pieces() counts them.
void MicBuilder::piece(int phase, int i, std::byte* scratch) noexcept {
  switch (phase) {
    case 0:
      ways_.find(shot_.place, shot_.aim);
      return;
    case 1:
      for (std::size_t b = 0; b < band_.size(); i -= band_[b].gathers(), ++b)
        if (i < band_[b].gathers()) return band_[b].gather(i, ways_, shot_, curve_[b], scratch);
      for (std::size_t g = 0; g < low_.size(); i -= low_[g].hears(), ++g)
        if (i < low_[g].hears()) return low_[g].hear(i, shot_, curve_[MicBand::kBands + g], scratch);
      return;
    case 2:
      for (MicBand& band : band_) {
        if (i < band.answers()) return band.answer(i, scratch);
        i -= band.answers();
      }
      for (MicLow& low : low_) {
        if (i < low.rings()) return low.ring(i, scratch);
        i -= low.rings();
      }
      return;
    case 3:
      for (MicBand& band : band_) {
        if (i < band.backs()) return band.back(i, scratch);
        i -= band.backs();
      }
      for (MicLow& low : low_) {
        if (i < low.joins()) return low.join(i);
        i -= low.joins();
      }
      return;
    case 4:
      return add_up(i);
    default:
      return tables_.piece(i, {response_, samples_, groups_, ringing_, groups_ - others_}, table_, scratch);
  }
}

/// Every sample of its stretch from zero: what the grids say there, what each band says as far as its window
/// reaches, and the rise before the first sound. A part may have fewer patterns than the response, so its
/// second kind begins at a place of its own in the row.
void MicBuilder::add_up(int piece) noexcept {
  if (piece == 0) {  // and what the modes ring with after that, for the last layer
    std::fill(ringing_, ringing_ + modes_, std::complex<double>(0.0));
    for (const MicLow& low : low_) low.ringing(ringing_);
  }
  const std::ptrdiff_t wide = static_cast<std::ptrdiff_t>(groups_) * 8;
  const int from = kStretch * piece - MicResponse::kBefore, to = std::min(from + kStretch, samples_);
  for (int t = from; t < to; ++t) {
    float* const row = response_ + (t + MicResponse::kBefore) * wide;
    std::fill(row, row + wide, 0.0F);
    if (t < -kRise) continue;
    float* const along = row + 8 * static_cast<std::ptrdiff_t>(others_);
    for (const MicLow& low : low_) low.add(t, row, along);
    for (const MicBand& band : band_) {
      const int at = t + MicBand::kLead, left = band.samples() - at;  // in its window, and to where it ends
      if (left <= 0) continue;
      const Eight fade = Eight::of(
          left > band.fade() ? 1.0F
                             : static_cast<float>(0.5 - 0.5 * std::cos(kPi * (left - 0.5) / band.fade())));
      for (int g = 0; g < band.groups(); ++g) {
        float* const its = g < band.others() ? row + 8 * g : along + 8 * (g - band.others());
        fmadd(fade, Eight::load(band.at(at, g)), Eight::load(its)).store(its);
      }
    }
    if (t < 0) {
      const Eight rise = Eight::of(static_cast<float>(0.5 - 0.5 * std::cos(kPi * (t + kRise + 0.5) / kRise)));
      for (int g = 0; g < groups_; ++g) (rise * Eight::load(row + 8 * g)).store(row + 8 * g);
    }
  }
}

}  // namespace bdsm::output
