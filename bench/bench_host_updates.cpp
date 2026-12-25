// -- Benchmarks / Host updates: what the bridge's solve pays when strings change, per event -----------------
// OBJECT:    the update of the bridge's matrix after strings changed their impedance, on one thread. The bare
//            kernels on the matrix (BM_HostKernelRank1, BM_HostKernelRankK, BM_HostKernelWoodbury); the
//            cluster's whole service for 1 to 32 rows of the bridge (BM_HostUpdateRows), for a pedal event
//            (BM_PedalLift, BM_PedalLiftCompat), for one string (BM_HostUpdateCompat) and for a hammer's
//            strike point that moves (BM_StrikeMove).
// INVARIANT: one iteration is one update, whatever number of strings it takes in; no sample is stepped while
//            the timer runs. The cluster's rule to make the matrix anew after 64 changed rows is switched
//            off, so a timed update makes it anew only where the entry asks for that (path 3 of
//            BM_HostUpdateRows).
// ENFORCED:  structural (set_host_refresh_updates in every entry of the service; the kernels' entries work on
//            a copy of the matrix); in the service's entries a check after the loop, which reports an error
//            where an update failed. The kernels' entries do not look at a refusal; a change of 1% cannot
//            cause one. That an updated matrix equals one made anew is test_host_updates.cpp's.
// SEE:       host_update.hpp (the kernels, the three paths, and the cost model whose constants were fitted to
//            these times); cluster.hpp (the service: apply_host_updates); ADR-0002 3.7 (its design and first
//            measurements); bench_dampers.cpp (BM_DamperRelease, a pedal event on the piano's strings, which
//            leaves the matrix as it is).
//
// Why there is something to update. The strings stand on the bridge's rows: a row is one direction, vertical
// or horizontal, of one of its 16 segments. A string answers a push on its end with its impedance Z [kg/s],
// and each row carries the sum of its strings'. To step 460 strings without solving for each, the cluster
// keeps the admittance of the bridge with its strings on it, how every row answers a force on every other, as
// one matrix, M Y_H, of H x H numbers for H rows: Y_H is the bare bridge's admittance at the rows, and M what
// the strings' impedances make of it (host_update.hpp has the equations). It stays the same from sample to
// sample. But a change of tension changes Z, and so does a damper that comes down close to a string's end, or
// on a string without the added partial (cb_string.hpp; the piano's strings have it, and none of its dampers
// changes Z). Then the matrix must follow before the next sample.
//
// Three ways to follow a change on k rows, the "path" of BM_HostUpdateRows:
//   - 1, Sherman-Morrison: k corrections one after another, each one pass over the matrix (O(H^2 k) in all);
//   - 2, Woodbury: one correction for the k rows together, through a k x k system of its own;
//   - 3, refactor: the matrix made anew from the bridge and the new impedances (O(H^3)).
// The cluster takes the cheapest by a formula of H and k alone (host_update_costs), whose constants come from
// these times. It gives Sherman-Morrison for every k today.
//
// The scene (HostScale) has the size of a piano, not its tables: 230 plain strings from 27.5 Hz up, 30 to the
// octave, at most 48 modes each, on the segments of the piano's keys, over a board of 182 modes. H = 16 has
// the vertical rows only; H = 32 has both directions and twice the strings. With contacts there are 88
// hammers too, all at rest 1 cm below their strings, and 159 felt contacts. Hammers that rest are out of the
// step with their contacts (the live set, cluster_live.hpp), and an update works out nothing for them. What
// contacts = 1 adds to it is a look at each of the 159, whether the update concerns it, and a mark: all of
// them, whichever string changed, since they hang on the one bridge. Nothing has a damper: the entries change
// the impedances themselves, and BM_StrikeMove a strike point.
//
//   entry, arguments                 one iteration               argument values
//   BM_HostUpdateCompat<T>/contacts  one string                  contacts 0: no hammers; 1: hammers and 159
//                                                                contacts
//   BM_PedalLiftCompat<T>/contacts   362 strings                 the same
//   BM_HostKernelRank1/H             one row                     H = 16, 32
//   BM_HostKernelRankK/H/k           k rows, one by one          H = 16, 32; k = 2, 4, 8, 16, 32 updates (at
//                                                                16/32 each row twice)
//   BM_HostKernelWoodbury/H/k        k rows together             the same, each row once: 16/32 has only 16
//                                                                rows
//   BM_HostUpdateRows<T>/H/k/path    k rows, one string on each  16/1/1; and H = 32 with k = 1, 2, 4, 8, 16,
//                                                                32 rows and path = 1, 2, 3
//   BM_PedalLift<T>/contacts         362 strings, 30 rows        contacts 0, 1
//   BM_StrikeMove<T>/contacts        one string, no row          contacts 0, 1
//
// 362 strings are those of the keys with a damper (MIDI 21 to 89: 181 strings in two directions), which a
// pedal moves together; they stand on 30 of the 32 rows. The piano's own pedal no longer needs this service
// (see above); its two entries keep their name and time a change of that size, whatever makes it. T is the
// audio path's number type, bdsm::sample_t: double unless the build defines BDSM_FLOAT=1; the matrix itself
// is always double.
//
//   counter            what it says
//   rows               the rows whose impedance the last update changed; for BM_HostKernelWoodbury the rows
//                      of the one update
//   strings            the strings of a pedal event: 362
//   contact_diagonals  the contacts that the last update concerned: 159 with contacts, though only one string
//                      moved. One of a hammer that moves gets its own entry in the contact solver's matrix
//                      then and there; here every hammer rests, and none does
//
// Why two entries are called Compat. The file also compiles in the tree before the service (commit e9d7c69,
// 2026-12-05), where host_update.hpp does not exist. BM_HostUpdateCompat and BM_PedalLiftCompat use only
// update_string_impedances(), a call that both trees have, so the same two entries time before and after. (In
// that tree bdsm::sample_t is float unless the build defines BDSM_DOUBLE=1: compare builds of one type.) The
// others need the service and are left out there. In these two the strings are changed with the timer paused;
// pausing it costs some tenths of a microsecond per iteration in both trees.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <numbers>
#include <random>
#include <span>
#include <vector>

#include <benchmark/benchmark.h>

#include "bdsm/assemblies/bridge.hpp"
#include "bdsm/assemblies/synthetic_board.hpp"
#include "bdsm/config.hpp"
#include "bdsm/junctions/cluster.hpp"
#include "bdsm/resonators/cb_string.hpp"
#include "bdsm/resonators/modal_bank.hpp"
#include "bdsm/resonators/mode_design.hpp"
#include "bdsm/resonators/string_layout.hpp"
#include "bdsm/resonators/string_modes.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/rt/denormal.hpp"
// 1 where the tree has the update service; 0 in the older one (the overview's last paragraph).
#if __has_include("bdsm/junctions/host_update.hpp")
#include "bdsm/junctions/host_update.hpp"
#define BDSM_BENCH_HOST_SERVICE 1
#else
#define BDSM_BENCH_HOST_SERVICE 0
#endif

namespace {
constexpr double kHostFs = 48000.0;  ///< the sample rate [Hz]

// ===========================================================================================================
// The scene
// ===========================================================================================================

/// A bridge of piano size with its strings and, if asked for, hammers (the overview's "The scene"). Built
/// once per benchmark, untimed; it owns its memory; one thread.
template <class T>
struct HostScale {
  static constexpr int kStrings = 230;                      ///< strings, before their two directions
  static constexpr int kKeys = 88;                          ///< keys; each has a hammer if there are contacts
  std::unique_ptr<bdsm::HeapArena> arena;                   ///< the memory of the parts below
  bdsm::SyntheticBoard sb;                                  ///< ADR-0002's draft board: 182 modes to 1.5 kHz
  bdsm::TwoAxisBridge<T> br;                                ///< the bridge on it: 16 segments, two directions
  bdsm::StringLayout<T> layout;                             ///< the strings' modes, side by side
  std::vector<std::unique_ptr<bdsm::CBString<T>>> strings;  ///< by cluster index; the two directions in turn
  std::vector<std::unique_ptr<bdsm::ModalBank<T>>> hammers;  ///< one mass of 8 g per key, with contacts
  bdsm::Cluster<T> cluster;                                  ///< everything above, solved together
  std::vector<int> damped;  ///< strings of the keys with a damper (to MIDI 89)
  bool ok = false;          ///< prepared, with the rows asked for

  /// The scene with `rows` = 16 (vertical strings only) or 32 (both directions), with hammers and contacts or
  /// without, and at most modes_per_string modes a string. Check ok afterwards.
  HostScale(int rows, bool contacts, int modes_per_string = 48) {
    const bool two_axis = rows == 32;
    const int pols = two_axis ? 2 : 1;
    bdsm::SyntheticBoardSpec spec;
    std::vector<int> mode_counts;
    for (int i = 0; i < kStrings; ++i)
      mode_counts.push_back(
          std::min(modes_per_string, bdsm::string_mode_count(physics(i, modes_per_string), kHostFs)));
    const int board_modes = bdsm::SyntheticBoard::mode_count(spec);
    // The cluster's room. Its solver ports, 88 + 230, allow a hammer one port however many strings it
    // strikes; but the loop below registers the hammer's port again for every contact, two ports each time,
    // so the table is full after 159 contacts and the cluster refuses the other 71.
    typename bdsm::Cluster<T>::Capacity cap{.banks = 1 + (contacts ? kKeys : 0),
                                            .strings = pols * kStrings,
                                            .ports = contacts ? kKeys + kStrings : 1,
                                            .junctions = 0,
                                            .contacts = contacts ? kStrings : 0,
                                            .terms = contacts ? 2 * kStrings : 1,
                                            .host_ports = 32};
    typename bdsm::StringLayout<T>::Capacity lcap{pols * kStrings, 0, 2};
    for (const int m : mode_counts) lcap.modes += pols * m;
    std::size_t bytes = bdsm::SyntheticBoard::required_bytes(spec) +
                        bdsm::ModalBank<T>::required_bytes(board_modes, 32, 64) +
                        static_cast<std::size_t>(board_modes) * 8 + bdsm::Cluster<T>::required_bytes(cap) +
                        bdsm::StringLayout<T>::required_bytes(lcap) + 8192;
    if (contacts) bytes += static_cast<std::size_t>(kKeys) * (bdsm::ModalBank<T>::required_bytes(1, 1) + 64);
    arena = std::make_unique<bdsm::HeapArena>(bytes);
    if (sb.init(*arena, spec) != bdsm::Status::ok) return;
    if (br.init(*arena, sb.description(), kHostFs) != bdsm::Status::ok) return;
    (void)layout.init(*arena, lcap);
    (void)cluster.init(*arena, cap, kHostFs);
    const int b = cluster.add_bank(&br.board());
    std::vector<int> hammer_bank;
    if (contacts) {
      bdsm::ModeCoeffs hc;
      (void)bdsm::design_rigid_body(0.008, kHostFs, hc);
      for (int k = 0; k < kKeys; ++k) {
        auto h = std::make_unique<bdsm::ModalBank<T>>();
        (void)h->init(*arena, 1, 1, kHostFs);
        h->set_mode(0, hc);
        h->set_weight(0, 0, 1.0);
        h->prepare();
        hammer_bank.push_back(cluster.add_bank(h.get()));
        hammers.push_back(std::move(h));
      }
    }
    // The strings, spread over the 88 keys from low to high: 2 or 3 to a key, on that key's bridge segment.
    for (int i = 0; i < kStrings; ++i) {
      const bdsm::StringPhysics sp = physics(i, modes_per_string);
      const int note = 21 + (88 * i) / kStrings;
      const int k = sb.segment_of_note(note);
      for (int pol = 0; pol < pols; ++pol) {
        auto s = std::make_unique<bdsm::CBString<T>>();
        (void)s->init(layout, mode_counts[static_cast<std::size_t>(i)], 1, kHostFs);
        const double pos[1] = {0.125};  // one port inside the string: the strike point, at 1/8 of its length
        (void)bdsm::configure_cb_string(*s, sp, pos);
        const int si =
            cluster.add_string(s.get(), b, pol == 0 ? br.vertical_port(k) : br.horizontal_port(k), 1.0);
        if (note < 90) damped.push_back(si);
        if (contacts && pol == 0) {  // the hammer pushes the vertical direction only
          const bdsm::Term row[2] = {
              {cluster.bank_port(hammer_bank[static_cast<std::size_t>(note - 21)], 0), 1.0},
              {cluster.string_port(si, 0), -1.0}};
          (void)cluster.add_contact(row, bdsm::ContactLaw::from_reference(130.0, 1e-3, 2.6, 0.1));
        }
        strings.push_back(std::move(s));
      }
    }
    ok = cluster.prepare() == bdsm::Status::ok && cluster.host_ports() == rows;
    // Every hammer 1 cm below its strings, every string set moving, and 64 samples run.
    for (int c = 0; c < cluster.contacts(); ++c) cluster.set_contact_compression(c, -0.01);
    for (auto& s : strings) s->bank().set_state(0, 0.0, 1e-3);
    for (int n = 0; n < 64; ++n) cluster.step();
  }
  /// String i's physics: the default steel string, its tension set for 27.5 Hz x 2^(i / 30).
  static bdsm::StringPhysics physics(int i, int modes_per_string) {
    bdsm::StringPhysics sp;
    sp.max_modes = modes_per_string;
    sp.tension_n = bdsm::string_tension_for_f0(sp, 27.5 * std::pow(2.0, i / 30.0));
    return sp;
  }
  /// Multiply the stiffness that string s shows its end, K_bb [N/m], by f and prepare the string again: a
  /// change of its impedance Z that needs neither a damper nor the service.
  void scale_kbb(int s, double f) {
    bdsm::CBString<T>& str = *strings[static_cast<std::size_t>(s)];
    str.set_boundary(str.boundary_mass(), str.boundary_stiffness() * f);
    (void)str.prepare();
  }
};

// ===========================================================================================================
// Through the call that is older than the service
// ===========================================================================================================

/// One string's change, taken in by update_string_impedances(): its new Z is read, its row corrected, and
/// with contacts (range(0) = 1) each contact looked at and marked (the overview's "The scene"). The string
/// changes with the timer paused: another one each time (37 apart), its K_bb by 1%.
///
/// Even iterations raise K_bb and odd ones lower it, but they never meet: 460 is even, so string 37 i mod 460
/// has i's parity. The vertical strings (even) are always raised, the horizontal ones always lowered, by 1%
/// every 460 iterations. The impedances drift, then, instead of going back and forth. The work of an update
/// does not depend on their values.
template <class T>
void BM_HostUpdateCompat(benchmark::State& state) {
  bdsm::DenormalGuard guard;
  HostScale<T> hs(32, state.range(0) != 0);
  if (!hs.ok) {
    state.SkipWithError("the host did not prepare");
    return;
  }
  hs.cluster.set_host_refresh_updates(1 << 30);  // no refactor after 64 rows
  int i = 0;
  for (auto _ : state) {
    state.PauseTiming();
    const int s = (37 * i) % static_cast<int>(hs.strings.size());
    hs.scale_kbb(s, (i & 1) != 0 ? 1.0 / 1.01 : 1.01);
    const int one[1] = {s};
    state.ResumeTiming();
    benchmark::DoNotOptimize(hs.cluster.update_string_impedances(one));
    ++i;
  }
  if (!hs.cluster.prepared()) state.SkipWithError("an update failed");
}
/// The pedal's 362 strings through the same call: K_bb of all 362 damped strings up by 1% in one iteration,
/// back in the next, with the timer paused; then one call that takes them all in. range(0) = contacts.
template <class T>
void BM_PedalLiftCompat(benchmark::State& state) {
  bdsm::DenormalGuard guard;
  HostScale<T> hs(32, state.range(0) != 0);
  if (!hs.ok) {
    state.SkipWithError("the host did not prepare");
    return;
  }
  hs.cluster.set_host_refresh_updates(1 << 30);  // no refactor after 64 rows
  int i = 0;
  for (auto _ : state) {
    state.PauseTiming();
    for (const int s : hs.damped) hs.scale_kbb(s, (i & 1) != 0 ? 1.0 / 1.01 : 1.01);
    state.ResumeTiming();
    benchmark::DoNotOptimize(hs.cluster.update_string_impedances(hs.damped));
    ++i;
  }
  state.counters["strings"] = static_cast<double>(hs.damped.size());
  if (!hs.cluster.prepared()) state.SkipWithError("an update failed");
}
BENCHMARK(BM_HostUpdateCompat<bdsm::sample_t>)->Arg(0)->Arg(1)->Unit(benchmark::kMicrosecond);
BENCHMARK(BM_PedalLiftCompat<bdsm::sample_t>)->Arg(0)->Arg(1)->Unit(benchmark::kMicrosecond);

#if BDSM_BENCH_HOST_SERVICE

// ===========================================================================================================
// The bare kernels
// ===========================================================================================================
// The three entries below work on a copy of the matrix and time host_update.hpp's kernels alone, to compare
// with ADR-0002 3.7's measurements and to see at which k one path would pass the other. (The two for k rows
// also read each row's impedance from the cluster.) The changes are +1% and -1% of a row's impedance in turn,
// so the matrix goes back and forth between two states.

/// A copy of the prepared cluster's matrix M Y_H, H x H, row by row.
template <class T>
std::vector<double> host_block(const bdsm::Cluster<T>& c) {
  const int n = c.host_ports();
  std::vector<double> m(static_cast<std::size_t>(n * n));
  for (int i = 0; i < n; ++i)
    for (int j = 0; j < n; ++j) m[static_cast<std::size_t>(i * n + j)] = c.host_MY(i, j);
  return m;
}

/// One Sherman-Morrison correction of row 5, for range(0) = H = 16 or 32 rows.
void BM_HostKernelRank1(benchmark::State& state) {
  const int n = static_cast<int>(state.range(0));
  HostScale<bdsm::sample_t> hs(n, false);
  if (!hs.ok) {
    state.SkipWithError("the host did not prepare");
    return;
  }
  std::vector<double> a = host_block(hs.cluster), u(static_cast<std::size_t>(n));
  const double dz = 0.01 * hs.cluster.host_Z(5);
  int i = 0;
  for (auto _ : state) {
    double den = 1.0;
    // 1e-3: the least denominator the kernel accepts, the cluster's own limit.
    bool ok = bdsm::host_rank_one_update(a.data(), n, n, 5, (i & 1) != 0 ? -dz : dz, 1e-3, u.data(), den);
    benchmark::DoNotOptimize(ok);
    benchmark::ClobberMemory();
    ++i;
  }
}
/// range(1) = k Sherman-Morrison corrections one after another, on rows 0, 3, 6, ... of range(0) = H (counted
/// round, so with H = 16 and k = 32 every row comes twice).
void BM_HostKernelRankK(benchmark::State& state) {
  const int n = static_cast<int>(state.range(0));
  const int k = static_cast<int>(state.range(1));
  HostScale<bdsm::sample_t> hs(n, false);
  if (!hs.ok) {
    state.SkipWithError("the host did not prepare");
    return;
  }
  std::vector<double> a = host_block(hs.cluster), u(static_cast<std::size_t>(n));
  int i = 0;
  for (auto _ : state) {
    for (int t = 0; t < k; ++t) {
      const int r = (3 * t) % n;
      const double dz = 0.01 * hs.cluster.host_Z(r) * ((i & 1) != 0 ? -1.0 : 1.0);
      double den = 1.0;
      benchmark::DoNotOptimize(bdsm::host_rank_one_update(a.data(), n, n, r, dz, 1e-3, u.data(), den));
    }
    benchmark::ClobberMemory();
    ++i;
  }
}
/// One Woodbury correction of the same rows together, each once and in rising order. So H = 16 with k = 32 is
/// an update of 16 rows, not the 32 updates that BM_HostKernelRankK/16/32 makes.
void BM_HostKernelWoodbury(benchmark::State& state) {
  const int n = static_cast<int>(state.range(0));
  const int k = static_cast<int>(state.range(1));
  HostScale<bdsm::sample_t> hs(n, false);
  if (!hs.ok) {
    state.SkipWithError("the host did not prepare");
    return;
  }
  std::vector<double> a = host_block(hs.cluster);
  const auto N = static_cast<std::size_t>(n);
  const auto K = static_cast<std::size_t>(k);
  // The kernel's scratch, which a cluster takes from its arena.
  std::vector<double> U(K * N), V(K * N), G(K * K), L(K * K), h(K * K), c(K), neg(K), dz(K);
  std::vector<int> rows;
  for (int t = 0; t < k; ++t) rows.push_back((3 * t) % n);
  std::sort(rows.begin(), rows.end());
  rows.erase(std::unique(rows.begin(), rows.end()), rows.end());
  const int kk = static_cast<int>(rows.size());
  int i = 0;
  for (auto _ : state) {
    for (int t = 0; t < kk; ++t)
      dz[static_cast<std::size_t>(t)] =
          0.01 * hs.cluster.host_Z(rows[static_cast<std::size_t>(t)]) * ((i & 1) != 0 ? -1.0 : 1.0);
    double pivot = 1.0;
    benchmark::DoNotOptimize(bdsm::host_woodbury_update(a.data(), n, n, rows.data(), dz.data(), kk, 1e-3,
                                                        U.data(), V.data(), G.data(), L.data(), h.data(),
                                                        c.data(), neg.data(), pivot));
    benchmark::ClobberMemory();
    ++i;
  }
  state.counters["rows"] = kk;
}
BENCHMARK(BM_HostKernelRank1)->Arg(16)->Arg(32);
BENCHMARK(BM_HostKernelRankK)->ArgsProduct({{16, 32}, {2, 4, 8, 16, 32}});
BENCHMARK(BM_HostKernelWoodbury)->ArgsProduct({{16, 32}, {2, 4, 8, 16, 32}});

// ===========================================================================================================
// The service, end to end
// ===========================================================================================================

/// The cluster's whole service for k = range(1) strings on k rows of range(0) = H: each string's new Z handed
/// over (set_string_impedance), then apply_host_updates(): the strings committed, each touched row's sum
/// formed again over all its strings, and the matrix corrected by the path range(2) = 1, 2 or 3 (the
/// overview). Row r's string is the first on it; rows 0 to 15 are the vertical ones. No contacts. What this
/// costs above the kernel of the same k and path is the service's own work.
///
/// The argument is a HostUpdateMethod, so 0 would be the cluster's own choice; no entry takes it. Path 3 is
/// what the cluster does after 64 changed rows, or when a correction would lose too much precision.
template <class T>
void BM_HostUpdateRows(benchmark::State& state) {
  bdsm::DenormalGuard guard;
  const int n = static_cast<int>(state.range(0));
  const int k = static_cast<int>(state.range(1));
  HostScale<T> hs(n, false);
  if (!hs.ok || k > n) {
    state.SkipWithError("the host did not prepare");
    return;
  }
  bdsm::Cluster<T>& c = hs.cluster;
  c.set_host_refresh_updates(1 << 30);  // no refactor after 64 rows
  c.set_host_update_method(static_cast<bdsm::HostUpdateMethod>(state.range(2)));
  // One string per row, the first on each of the first k rows, and the impedance it starts with.
  std::vector<int> pick;
  std::vector<double> z0;
  for (int a = 0; a < k; ++a) {
    const int s = c.host_row_members(a)[0];
    pick.push_back(s);
    z0.push_back(hs.strings[static_cast<std::size_t>(s)]->Z());
  }
  int i = 0;
  for (auto _ : state) {
    const double f = (i & 1) != 0 ? 1.0 : 1.01;
    for (int t = 0; t < k; ++t)
      (void)c.set_string_impedance(pick[static_cast<std::size_t>(t)], z0[static_cast<std::size_t>(t)] * f);
    benchmark::DoNotOptimize(c.apply_host_updates());
    ++i;
  }
  state.counters["rows"] = c.last_host_update().rows;
  if (!c.prepared()) state.SkipWithError("an update failed");
}
BENCHMARK(BM_HostUpdateRows<bdsm::sample_t>)
    ->ArgsProduct({{16}, {1}, {1}})
    ->ArgsProduct({{32}, {1, 2, 4, 8, 16, 32}, {1, 2, 3}})
    ->Unit(benchmark::kMicrosecond);

/// As many strings as the sustain pedal moves: the impedances of all 362 damped ones change at one tick, up
/// by 1% in one iteration and back in the next, handed over one by one and taken in by one
/// apply_host_updates(). 30 rows change. No dampers move here: what they cost by themselves is
/// bench_dampers.cpp's BM_DamperRelease, where a hook sets each string's dashpot. range(0) = contacts: with
/// them every contact is looked at as well.
template <class T>
void BM_PedalLift(benchmark::State& state) {
  bdsm::DenormalGuard guard;
  HostScale<T> hs(32, state.range(0) != 0);
  if (!hs.ok) {
    state.SkipWithError("the host did not prepare");
    return;
  }
  bdsm::Cluster<T>& c = hs.cluster;
  c.set_host_refresh_updates(1 << 30);  // no refactor after 64 rows
  std::vector<double> z0;
  for (const int s : hs.damped) z0.push_back(hs.strings[static_cast<std::size_t>(s)]->Z());
  int i = 0;
  for (auto _ : state) {
    const double f = (i & 1) != 0 ? 1.0 : 1.01;
    for (std::size_t t = 0; t < hs.damped.size(); ++t) (void)c.set_string_impedance(hs.damped[t], z0[t] * f);
    benchmark::DoNotOptimize(c.apply_host_updates());
    ++i;
  }
  state.counters["strings"] = static_cast<double>(hs.damped.size());
  state.counters["rows"] = c.last_host_update().rows;
  if (!c.prepared()) state.SkipWithError("an update failed");
}
BENCHMARK(BM_PedalLift<bdsm::sample_t>)->Arg(0)->Arg(1)->Unit(benchmark::kMicrosecond);

// ===========================================================================================================
// A strike point that moves
// ===========================================================================================================

/// What BM_StrikeMove gives the cluster as its commit hook, the function a cluster calls for each staged
/// string at an update: it moves the string's strike point to the other of two places. Moving a port means
/// new weights, the mode shapes sin(n pi x) at the new place, and a new psi = x, the share of the end's
/// motion felt there; then the string is prepared again (O(modes)). The weights are worked out beforehand.
template <class T>
struct StrikeHook {
  static constexpr double kX[2] = {0.125, 0.135};  ///< the two strike points, as shares of the length
  std::vector<bdsm::CBString<T>*> str;             ///< the strings, by cluster index
  std::vector<double> w;                           ///< from off[s] on, s's weights at kX[0], then at kX[1]
  std::vector<std::size_t> off;                    ///< where each string's weights begin in w
  std::vector<int> next;                           ///< the strike point each string's next commit moves to
  /// The hook: ctx is the StrikeHook, s the string being committed. Real-time safe, as the cluster asks.
  static void commit(void* ctx, int s) noexcept BDSM_NONBLOCKING {
    auto* self = static_cast<StrikeHook*>(ctx);
    const auto i = static_cast<std::size_t>(s);
    bdsm::CBString<T>& st = *self->str.data()[i];
    const int m = st.bank().modes();
    const int p = self->next.data()[i];
    const double* wi =
        self->w.data() + self->off.data()[i] + static_cast<std::size_t>(p) * static_cast<std::size_t>(m);
    for (int k = 0; k < m; ++k) st.bank().set_weight(0, k, wi[k]);
    st.set_psi(0, kX[p]);
    (void)st.prepare();
    self->next.data()[i] = 1 - p;
  }
};

/// One vertical string's strike point moves (a parameter a player may turn while playing), committed at once
/// through the hook; the string is another one each time, 37 further on. Its impedance Z stays, so no row of
/// the matrix changes (rows = 0). What changes is how a force at the strike point moves the string, and with
/// it the entries the contact solver keeps: with contacts (range(0) = 1) the service looks at every contact
/// on the bridge, 159 of them, though one string moved, and marks those entries out of date; they are worked
/// out when a hammer that rests now comes back. The hook's new preparation of the string is in the time.
template <class T>
void BM_StrikeMove(benchmark::State& state) {
  bdsm::DenormalGuard guard;
  HostScale<T> hs(32, state.range(0) != 0);
  if (!hs.ok) {
    state.SkipWithError("the host did not prepare");
    return;
  }
  bdsm::Cluster<T>& c = hs.cluster;
  c.set_host_refresh_updates(1 << 30);  // no refactor after 64 rows
  StrikeHook<T> hook;
  for (const auto& s : hs.strings) {
    const int m = s->bank().modes();
    hook.str.push_back(s.get());
    hook.off.push_back(hook.w.size());
    hook.next.push_back(1);  // HostScale built the string with its strike point at kX[0]
    for (const double x : StrikeHook<T>::kX)
      for (int k = 0; k < m; ++k) hook.w.push_back(std::sin((k + 1) * std::numbers::pi * x));
  }
  c.set_string_commit_hook(&StrikeHook<T>::commit, &hook);
  const int vertical = static_cast<int>(hs.strings.size()) / 2;  // strings 2i: the vertical ones
  int i = 0;
  for (auto _ : state) {
    (void)c.stage_string_update(2 * ((37 * i) % vertical));
    benchmark::DoNotOptimize(c.apply_host_updates());
    ++i;
  }
  state.counters["rows"] = c.last_host_update().rows;
  state.counters["contact_diagonals"] = c.last_host_update().contact_diagonals;
  if (!c.prepared()) state.SkipWithError("an update failed");
}
BENCHMARK(BM_StrikeMove<bdsm::sample_t>)->Arg(0)->Arg(1)->Unit(benchmark::kMicrosecond);

#endif  // BDSM_BENCH_HOST_SERVICE

}  // namespace
