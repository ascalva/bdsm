#pragma once
// T21's scene library (scene.hpp): the builders of the benchmarks' piano-scale clusters, moved here
// from bench/ (the P3 plan, P3.1) so that the benchmarks and the scenes build the same objects:
//   - DampedStrings (bench_dampers' Scene): strings of a scene in one StringLayout on a board bank,
//     the damped ones with their dashpot driven by a DamperDriver; piano_strings() gives the typical
//     scene's (88 keys, the table's unisons, two polarizations, 8 keys held);
//   - PianoScaleWired (bench_core's): 230 synthetic strings x 2 polarizations on the board stand-in's
//     two-axis bridge with its 32 high-band elements, the FDN tail and the mics;
//   - scale_physics (bench_core's PianoScale::physics): the synthetic strings' physics.
// Public API of the tree before P3 only, as every builder of the library (scene.hpp). Each builder
// also takes the string order: the builder's own (the benchmarks') or sorted by host row (ADR-0003
// 9.1's "strings ordered by row": the order A5's builder emits; the row-ordered scenes), and the board's
// split into mode and port ranges for the job path (BoardSplit: Cluster::set_bank_ranges, P3.4 on).
// DampedStrings also takes what its strings are beyond the defaults: their storage, more interior ports,
// runs or none, and their form in the job path, a unit of each or ranges (StringOptions:
// Cluster::set_string_units and set_string_ranges, P3.5 on; proxy.hpp's ProxyPiano takes the form alone). A
// form is asked where the tree has it, so a tree without it builds the same cluster unsplit, whose serial
// step is the same either way.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

#include "bdsm/assemblies/board_standin.hpp"
#include "bdsm/assemblies/bridge.hpp"
#include "bdsm/assemblies/bridge_key.hpp"
#include "bdsm/assemblies/dampers.hpp"
#include "bdsm/assemblies/high_band_tail.hpp"
#include "bdsm/assemblies/piano_tables.hpp"
#include "bdsm/assemblies/standin_board.hpp"
#include "bdsm/junctions/cluster.hpp"
#include "bdsm/resonators/cb_string.hpp"
#include "bdsm/resonators/modal_bank.hpp"
#include "bdsm/resonators/mode_design.hpp"
#include "bdsm/resonators/string_layout.hpp"
#include "bdsm/resonators/string_modes.hpp"
#include "bdsm/rt/arena.hpp"

namespace bdsm::t21 {

/// Sets x.max_participants = p where x has that member (a Cluster's Capacity, an assembly's spec,
/// from the P3 plan's P3.3 on: the job path's participant bound), and does nothing where it has none
/// (a tree from before P3.3, which Leg B's scene digest compiles this library against). A template,
/// so that the member's absence makes its requirement false rather than an error.
template <class X>
void set_participant_bound(X& x, int p) noexcept {
  if constexpr (requires { x.max_participants = p; }) x.max_participants = p;
}

/// The benchmarks' and the scenes' sample rate.
inline constexpr double kSceneFs = 48000.0;

/// A builder's split of its board for the job path (Cluster::set_bank_ranges; ADR-0003 4.3's L0): its
/// mode ranges and port ranges. 1 x 1 (the default): not split, and no range room in the capacity.
struct BoardSplit {
  int mode_ranges = 1;  ///< the board's mode ranges asked
  int port_ranges = 1;  ///< the board's port ranges asked
  /// Whether a split is asked.
  [[nodiscard]] bool split() const noexcept { return mode_ranges != 1 || port_ranges != 1; }
};

/// Gives capacity x room for split s's ranges (Capacity::mode_ranges and port_ranges) where x has those
/// members (P3.3 on) and s splits; nothing otherwise.
template <class X>
void set_range_room(X& x, const BoardSplit& s) noexcept {
  if constexpr (requires {
                  x.mode_ranges = 1;
                  x.port_ranges = 1;
                }) {
    if (s.split()) {
      x.mode_ranges = s.mode_ranges;
      x.port_ranges = s.port_ranges;
    }
  }
}

/// Asks cluster c to split bank `bank` as s says, where the tree has Cluster::set_bank_ranges (P3.4
/// on), before its prepare(); true when asked and accepted, or when there is nothing to ask (s not
/// split, or a tree without it: the cluster is the same for its serial step).
template <class C>
bool ask_split(C& c, int bank, const BoardSplit& s) noexcept {
  if constexpr (requires { c.set_bank_ranges(bank, 1, 1); }) {
    if (s.split()) return c.set_bank_ranges(bank, s.mode_ranges, s.port_ranges) == Status::ok;
  }
  return true;
}

/// What a builder makes of its strings beyond its defaults, all of them alike. The storage, the ports and the
/// runs choose the kernels the strings' passes run (string_layout.hpp's segments, modal_bank.hpp's per-bank
/// loops on blocked or contiguous columns, its generic path from five bank ports on); the form (units,
/// mode_ranges, port_ranges) is the job path's, and changes no bit.
struct StringOptions {
  bool arena = false;    ///< each string in the arena itself (contiguous columns), in no StringLayout
  int interior = 0;      ///< interior ports of every string (0: the builder's own one to three)
  int interior_odd = 0;  ///< ... of the strings of odd index (0: as the others)
  bool runs = true;      ///< string runs (Cluster::set_string_runs); false: every string stepped per bank
  bool units = false;    ///< every string a unit of its own in the cluster's jobs (Cluster::set_string_units)
  int mode_ranges = 1;   ///< every string split into this many mode ranges at most (set_string_ranges)
  int port_ranges = 1;   ///< ... and port ranges
  /// Whether the strings are split into ranges.
  [[nodiscard]] bool split() const noexcept { return mode_ranges != 1 || port_ranges != 1; }
  /// Interior ports of the string of index i, of a builder that gives it `own` by itself.
  [[nodiscard]] int ports(int i, int own) const noexcept {
    const int n = i % 2 == 1 && interior_odd > 0 ? interior_odd : interior;
    return n > 0 ? n : own;
  }
};

/// Gives capacity x room for `strings` strings in the form `o` asks (Capacity::string_units, and range room
/// beside what set_range_room gave the board's) where x has those members (P3.5 on); nothing otherwise.
template <class X>
void set_string_room(X& x, int strings, const StringOptions& o) noexcept {
  if constexpr (requires { x.string_units = 1; }) {
    if (o.units || o.split()) x.string_units = strings;
    if (o.split()) {
      x.mode_ranges += strings * o.mode_ranges;
      x.port_ranges += strings * o.port_ranges;
    }
  }
}

/// Asks cluster c for the form `o` of its strings 0 .. strings - 1, where the tree has the calls (P3.5 on),
/// before its prepare(); true when every one was accepted, or there was nothing to ask.
template <class C>
bool ask_string_forms(C& c, int strings, const StringOptions& o) noexcept {
  if constexpr (requires {
                  c.set_string_units(0, true);
                  c.set_string_ranges(0, 1, 1);
                }) {
    for (int s = 0; s < strings; ++s) {
      if (o.units && c.set_string_units(s, true) != Status::ok) return false;
      if (o.split() && c.set_string_ranges(s, o.mode_ranges, o.port_ranges) != Status::ok) return false;
    }
  }
  return true;
}

/// The order a builder adds its strings in (to its StringLayout and its cluster alike): its own
/// (the benchmarks': DampedStrings' damped strings first, PianoScaleWired's string by string), or
/// sorted by host row, stably (so within a row in the builder's own order).
enum class StringOrder : std::uint8_t { source, by_row };

// ---- DampedStrings (bench_dampers) -----------------------------------------------------------------

/// A board bank with `rows` ports: the first half vertical rows, the rest horizontal ones with
/// placeholder admittances (bench_core's two-axis proxy), or all vertical (two_axis false).
template <class T>
void make_damper_board(ModalBank<T>& board, int modes, int rows, bool two_axis) {
  const int segments = two_axis ? rows / 2 : rows;
  for (int n = 0; n < modes; ++n) {
    ModeCoeffs c;
    (void)design_resonant_mode(50.0 + 5.0 * n, 20.0, 2.0, kSceneFs, c);
    board.set_mode(n, c);
    for (int s = 0; s < segments; ++s) board.set_weight(s, n, std::sin((n + 1) * 0.37 * (s + 1)));
    for (int s = segments; s < rows; ++s)
      board.set_weight(s, n, std::sqrt(0.1) * std::sin((n + 1) * 0.53 * (s - segments + 1)));
  }
  board.prepare();
}

/// One string of a DampedStrings cluster: its physics, damper and place.
struct DampedStringSpec {
  StringPhysics sp;
  DamperKeySpec dk;
  double c_full = 0.0;
  int row = 0;
  double w = 1.0;
  bool held = false;
  int damper = -1;  ///< its key's damper (the control layer's index)
  int note = 0;     ///< its key (0: none)
  bool added =
      false;  ///< with the added partial of ADR-0016 and a damper of two points, as the piano has them
  /// The modes of its bank.
  [[nodiscard]] int modes() const noexcept {
    return added ? string_bank_modes(sp, kSceneFs) : string_mode_count(sp, kSceneFs);
  }
};

/// Strings of a scene in one StringLayout on a board of board_modes modes (300 by default), as a
/// Cluster. A damped string takes hammer and damper ports with the dashpot, driven by the DamperDriver
/// (which owns the commit hook); any other string the hammer port only. In the source order the
/// layout's strings are the damped strings first, so each port count forms one run. A held string's
/// dashpot starts at engagement_held times its c_full, every other damped string's at c_full; every
/// string's first mode starts at velocity 1e-3 (every string awake). participants: the cluster's
/// participant bound (set_participant_bound; 1, Capacity's default, leaves it alone: the benchmarks'
/// clusters carve what they carved before). split: the board's split for the job path (BoardSplit;
/// not split by default). options: the strings' storage, ports, runs and form (StringOptions): the hammer's
/// port stays port 0 and a damped string's felt port 1, with its second point on port 2 where the string has
/// the piano's damper (DampedStringSpec::added) and that many ports; further interior ports follow
/// (kFurtherPorts).
template <class T>
struct DampedStrings {
  static constexpr int kBoardModes = 300;
  static constexpr int kDampers = 128;
  static constexpr int kMostInterior = 7;  ///< interior ports a string may be given
  /// Where the interior ports beside the hammer's and the damper's sit (StringOptions::interior), as
  /// fractions of the length: an undamped string's port 1 at the first.
  static constexpr double kFurtherPorts[kMostInterior - 1] = {0.21, 0.31, 0.43, 0.57, 0.69, 0.81};

  std::unique_ptr<HeapArena> arena;
  ModalBank<T> board;
  StringLayout<T> layout;
  std::vector<std::unique_ptr<CBString<T>>> strings;
  std::vector<DampedStringSpec> placed;  ///< the specs in the cluster's string order
  Cluster<T> cluster;
  DamperDriver<T> drv;
  bool ok = true;

  DampedStrings(const std::vector<DampedStringSpec>& specs, int rows, bool two_axis,
                double engagement_held = 0.0, StringOrder string_order = StringOrder::source,
                int participants = 1, BoardSplit split = {}, int board_modes = kBoardModes,
                StringOptions options = {}) {
    std::vector<const DampedStringSpec*> order;
    for (const DampedStringSpec& s : specs)
      if (s.dk.has_damper) order.push_back(&s);
    for (const DampedStringSpec& s : specs)
      if (!s.dk.has_damper) order.push_back(&s);
    if (string_order == StringOrder::by_row)
      std::stable_sort(order.begin(), order.end(),
                       [](const DampedStringSpec* a, const DampedStringSpec* b) { return a->row < b->row; });
    const auto interior = [&options](std::size_t i, const DampedStringSpec& s) {
      return options.ports(static_cast<int>(i), s.dk.has_damper ? (s.added ? 3 : 2) : 1);
    };
    typename StringLayout<T>::Capacity lc{static_cast<int>(specs.size()), 0, 3};
    std::size_t bytes = ModalBank<T>::required_bytes(board_modes, rows);
    for (std::size_t i = 0; i < order.size(); ++i) {
      const int m = order[i]->modes();
      const int ports = interior(i, *order[i]);
      ok = ok && ports <= kMostInterior;
      if (options.arena) {
        bytes += CBString<T>::required_bytes(m, ports);
      } else {
        lc.modes += m;
        lc.ports = std::max(lc.ports, ports + 1);  // and the boundary's
      }
    }
    if (!options.arena) bytes += StringLayout<T>::required_bytes(lc);
    if (!ok) return;
    typename Cluster<T>::Capacity cap{.banks = 1,
                                      .strings = static_cast<int>(specs.size()),
                                      .ports = 1,
                                      .junctions = 0,
                                      .contacts = 0,
                                      .terms = 1,
                                      .host_ports = rows};
    if (participants != 1) set_participant_bound(cap, participants);
    set_range_room(cap, split);
    set_string_room(cap, cap.strings, options);
    bytes += Cluster<T>::required_bytes(cap) + DamperDriver<T>::required_bytes(cap.strings, kDampers);
    arena = std::make_unique<HeapArena>(bytes + 65536);
    ok = board.init(*arena, board_modes, rows, kSceneFs) == Status::ok &&
         (options.arena || layout.init(*arena, lc) == Status::ok) &&
         cluster.init(*arena, cap, kSceneFs) == Status::ok &&
         drv.init(*arena, cluster, cap.strings, kDampers) == Status::ok;
    if (!ok) return;
    make_damper_board(board, board_modes, rows, two_axis);
    (void)cluster.add_bank(&board);
    if (!options.runs) ok = cluster.set_string_runs(false) == Status::ok;
    for (const DampedStringSpec* s : order) {
      auto str = std::make_unique<CBString<T>>();
      const int m = s->modes();
      const bool port = s->dk.has_damper;
      const int ports = interior(strings.size(), *s);
      const bool pair = port && s->added && ports > 2;
      ok = ok && (options.arena ? str->init(*arena, m, ports, kSceneFs)
                                : str->init(layout, m, ports, kSceneFs)) == Status::ok;
      double pos[kMostInterior] = {0.125, port ? s->dk.position : kFurtherPorts[0]};
      for (int p = 2; p < ports; ++p) pos[p] = pair && p == 2 ? s->dk.position : kFurtherPorts[p - 1];
      ok = ok &&
           configure_cb_string(*str, s->sp, std::span<const double>(pos, static_cast<std::size_t>(ports)),
                               s->added ? kSceneFs : 0.0) == Status::ok;
      const int idx = cluster.add_string(str.get(), 0, s->row, s->w);
      if (port) {
        const double e = s->held ? engagement_held : 1.0;
        ok = ok && configure_damper(*str, s->sp, 1, s->dk, s->c_full, pair) == Status::ok;
        ok = ok && drv.add_string(s->damper, idx, str.get(), s->c_full) == Status::ok;
        ok = ok && str->set_dashpot(e * s->c_full) == Status::ok;
      }
      strings.push_back(std::move(str));
      placed.push_back(*s);
    }
    drv.attach();
    ok = ok && ask_split(cluster, 0, split) &&
         ask_string_forms(cluster, static_cast<int>(strings.size()), options) &&
         cluster.prepare() == Status::ok;
    for (auto& s : strings) s->bank().set_state(0, 0.0, 1e-3);
  }
};

/// The keys held in the typical scene (their dampers lifted) and the proxy's struck chord.
inline constexpr int kHeldKeys[8] = {36, 43, 48, 55, 60, 64, 67, 72};

[[nodiscard]] inline bool held_key(int note) noexcept {
  for (const int h : kHeldKeys)
    if (h == note) return true;
  return false;
}

/// The piano's strings: 88 keys, the table's unisons, two polarizations (vertical on segment row,
/// horizontal on 16 + row when two_axis, else on the vertical row with weight sqrt(0.1)), the 8
/// keys of kHeldKeys held; damper d = note - 21 for a key with a damper. With the added partial, as the piano
/// has them.
inline std::vector<DampedStringSpec> piano_strings(bool two_axis) {
  std::vector<DampedStringSpec> out;
  for (int note = 21; note <= 108; ++note) {
    const StringKeySpec ks = default_piano_key(note, kSceneFs);
    const DamperKeySpec dk = default_piano_damper(note);
    const int seg = (note - 21) * 16 / 88;
    const bool h = held_key(note);
    for (int u = 0; u < ks.unison; ++u) {
      for (int pol = 0; pol < 2; ++pol) {
        DampedStringSpec s;
        s.sp = ks.strings[u];
        s.dk = dk;
        s.c_full = dk.has_damper ? damper_c_for_t60(s.sp, dk.position, dk.width_m, dk.t60_s) : 0.0;
        s.row = pol == 1 && two_axis ? 16 + seg : seg;
        s.w = pol == 1 && !two_axis ? std::sqrt(0.1) : 1.0;
        s.held = h;
        s.damper = dk.has_damper ? note - 21 : -1;
        s.note = note;
        s.added = true;
        out.push_back(s);
      }
    }
  }
  return out;
}

// ---- PianoScaleWired (bench_core) ------------------------------------------------------------------

/// String i's physics of the synthetic piano-scale clusters (bench_core's PianoScale): a plain
/// steel string tuned to 27.5 Hz 2^(i / 30) at a cap of modes_per_string modes.
[[nodiscard]] inline StringPhysics scale_physics(int i, int modes_per_string) {
  StringPhysics sp;
  sp.max_modes = modes_per_string;
  sp.tension_n = string_tension_for_f0(sp, 27.5 * std::pow(2.0, i / 30.0));
  return sp;
}

/// The wired two-axis bridge at piano scale (ADR-0002 steps I5 + A1 + I6): the board stand-in
/// (standin_board.hpp: 81 modes up to 1500 Hz on 2.1 x 1.45 m), its 32 high-band elements and
/// their drive's high-pass, n_strings strings x 2 polarizations (string i on the segment of note
/// 21 + 88 i / n_strings: vertical on v_k, horizontal on h_k, weight 1) in one StringLayout, every
/// string's first mode at velocity 1e-3. With fdn, BridgeKey's output path as well: the 32-line
/// FDN tail (one line per element) and the mics' radiation from the board's modes. participants:
/// the cluster's participant bound, and split the board's split, as DampedStrings takes them.
template <class T>
struct PianoScaleWired {
  std::unique_ptr<HeapArena> arena;
  StandinBoard sb;
  TwoAxisBridge<T> br;
  HighBandTail<T> tail;
  StringLayout<T> layout;
  std::vector<std::unique_ptr<CBString<T>>> strings;
  Cluster<T> cluster;
  bool ok = false;
  int elements = 0;

  PianoScaleWired(int n_strings, int modes_per_string, bool fdn,
                  StringOrder string_order = StringOrder::source, int participants = 1,
                  BoardSplit split = {}) {
    const BoardStandinSpec spec = default_board_standin();
    std::vector<int> mode_counts;
    for (int i = 0; i < n_strings; ++i)
      mode_counts.push_back(
          std::min(modes_per_string, string_mode_count(scale_physics(i, modes_per_string), kSceneFs)));
    typename Cluster<T>::Capacity cap{.banks = 1,
                                      .strings = 2 * n_strings,
                                      .ports = 1,
                                      .junctions = 0,
                                      .contacts = 0,
                                      .terms = 1,
                                      .host_ports = 32};
    if (participants != 1) set_participant_bound(cap, participants);
    set_range_room(cap, split);
    typename StringLayout<T>::Capacity lcap{2 * n_strings, 0, 2};
    for (const int m : mode_counts) lcap.modes += 2 * m;
    HeapArena probe(StandinBoard::required_bytes(spec));
    StandinBoard sizing;
    if (sizing.init(probe, spec) != Status::ok) return;
    const BoardDescription d0 = sizing.description();
    const std::size_t bytes = StandinBoard::required_bytes(spec) + TwoAxisBridge<T>::required_bytes(d0, 32) +
                              HighBandTail<T>::required_bytes(d0.modal_density_per_hz, kSceneFs) +
                              Cluster<T>::required_bytes(cap) + StringLayout<T>::required_bytes(lcap) + 8192;
    arena = std::make_unique<HeapArena>(bytes);
    if (sb.init(*arena, spec) != Status::ok) return;
    const BoardDescription d = sb.description();
    HighBandElement el[64];
    elements = default_high_band(d, kSceneFs, el);
    if (br.init(*arena, d, kSceneFs,
                std::span<const HighBandElement>(el, static_cast<std::size_t>(elements))) != Status::ok)
      return;
    if (fdn) {
      FdnTailParams p = bridge_key_fdn_defaults();
      p.board.modal_density_per_hz = d.modal_density_per_hz;
      p.board.loss_factor = d.loss_factor;
      p.board.modal_cutoff_hz = d.band_edge_hz;
      if (tail.init(*arena, elements, kSceneFs, p) != Status::ok) return;
    }
    (void)layout.init(*arena, lcap);
    (void)cluster.init(*arena, cap, kSceneFs);
    const int b = cluster.add_bank(&br.board());
    struct Slot {
      int i;
      int port;
    };
    std::vector<Slot> slots;
    for (int i = 0; i < n_strings; ++i) {
      const int k = sb.segment_of_note(21 + (88 * i) / n_strings);
      slots.push_back({i, br.vertical_port(k)});
      slots.push_back({i, br.horizontal_port(k)});
    }
    if (string_order == StringOrder::by_row)
      std::stable_sort(slots.begin(), slots.end(),
                       [](const Slot& a, const Slot& c) { return a.port < c.port; });
    for (const Slot& sl : slots) {
      auto s = std::make_unique<CBString<T>>();
      (void)s->init(layout, mode_counts[static_cast<std::size_t>(sl.i)], 1, kSceneFs);
      const double pos[1] = {0.125};
      (void)configure_cb_string(*s, scale_physics(sl.i, modes_per_string), pos);
      (void)cluster.add_string(s.get(), b, sl.port, 1.0);
      strings.push_back(std::move(s));
    }
    ok = ask_split(cluster, b, split) && cluster.prepare() == Status::ok && cluster.host_ports() == 32 &&
         cluster.string_runs() == 1 && elements == 32;
    for (auto& s : strings) s->bank().set_state(0, 0.0, 1e-3);
  }
};

}  // namespace bdsm::t21
