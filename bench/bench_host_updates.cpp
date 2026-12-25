// Control-rate host updates (ADR-0002 3.7, step A2) on the piano-scale bridge: the synthetic
// board's 16 segments (vertical rows only, H = 16, or both axes [v | h], H = 32), 230 strings on
// their notes' segments (both polarizations with two axes), strings in one StringLayout, and
// optionally 88 hammers with a contact on each vertical string (230 contacts, 318 solver ports),
// all open (hammers at rest 1 cm away). S below is bdsm::sample_t, the audio path's sample type.
//
//   BM_HostKernelRank1/H, BM_HostKernelRankK/H/k, BM_HostKernelWoodbury/H/k: the bare kernels of
//     host_update.hpp on the block's M Y_H (one update; k sequential updates; one rank-k update),
//     to compare with ADR 3.7's measurements and to place the crossover.
//   BM_HostUpdateRows<S>/H/k/path: the service end to end for k strings on k rows staged at
//     once (set_string_impedance, apply_host_updates), the path forced (1 Sherman-Morrison,
//     2 Woodbury, 3 refactor); k = 1 is one update.
//   BM_PedalLift<S>/contacts: the sustain pedal lifting (and, next iteration, dropping) every
//     damper at once: the Z of every damped string (the 181 strings below MIDI 90, B14, both
//     polarizations: 362, on 30 of the 32 rows) changes at one tick, end to end.
//   BM_HostUpdateCompat<S>/contacts and BM_PedalLiftCompat<S>/contacts: the same through
//     update_string_impedances, which both e9d7c69 and the service have, the strings re-prepared
//     outside the timed part (PauseTiming costs about 0.2-0.5 us per iteration in both): the
//     before/after comparison. The rest needs the service and is skipped at e9d7c69.
//   BM_StrikeMove<S>/contacts: one string's strike point moves through the commit hook (its G
//     and interior Y0 change, its Z does not), applied at once.
//
// One iteration = one update (or one pedal event).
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
#if __has_include("bdsm/junctions/host_update.hpp")
#include "bdsm/junctions/host_update.hpp"
#define BDSM_BENCH_HOST_SERVICE 1
#else
#define BDSM_BENCH_HOST_SERVICE 0
#endif

namespace {
constexpr double kHostFs = 48000.0;

template <class T>
struct HostScale {
  static constexpr int kStrings = 230;
  static constexpr int kKeys = 88;
  std::unique_ptr<bdsm::HeapArena> arena;
  bdsm::SyntheticBoard sb;
  bdsm::TwoAxisBridge<T> br;
  bdsm::StringLayout<T> layout;
  std::vector<std::unique_ptr<bdsm::CBString<T>>> strings;
  std::vector<std::unique_ptr<bdsm::ModalBank<T>>> hammers;
  bdsm::Cluster<T> cluster;
  std::vector<int> damped;  // strings whose key has a damper (MIDI note below 90)
  bool ok = false;

  HostScale(int rows, bool contacts, int modes_per_string = 48) {
    const bool two_axis = rows == 32;
    const int pols = two_axis ? 2 : 1;
    bdsm::SyntheticBoardSpec spec;
    std::vector<int> mode_counts;
    for (int i = 0; i < kStrings; ++i)
      mode_counts.push_back(
          std::min(modes_per_string, bdsm::string_mode_count(physics(i, modes_per_string), kHostFs)));
    const int board_modes = bdsm::SyntheticBoard::mode_count(spec);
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
    for (int i = 0; i < kStrings; ++i) {
      const bdsm::StringPhysics sp = physics(i, modes_per_string);
      const int note = 21 + (88 * i) / kStrings;
      const int k = sb.segment_of_note(note);
      for (int pol = 0; pol < pols; ++pol) {
        auto s = std::make_unique<bdsm::CBString<T>>();
        (void)s->init(layout, mode_counts[static_cast<std::size_t>(i)], 1, kHostFs);
        const double pos[1] = {0.125};
        (void)bdsm::configure_cb_string(*s, sp, pos);
        const int si =
            cluster.add_string(s.get(), b, pol == 0 ? br.vertical_port(k) : br.horizontal_port(k), 1.0);
        if (note < 90) damped.push_back(si);
        if (contacts && pol == 0) {
          const bdsm::Term row[2] = {
              {cluster.bank_port(hammer_bank[static_cast<std::size_t>(note - 21)], 0), 1.0},
              {cluster.string_port(si, 0), -1.0}};
          (void)cluster.add_contact(row, bdsm::ContactLaw::from_reference(130.0, 1e-3, 2.6, 0.1));
        }
        strings.push_back(std::move(s));
      }
    }
    ok = cluster.prepare() == bdsm::Status::ok && cluster.host_ports() == rows;
    for (int c = 0; c < cluster.contacts(); ++c) cluster.set_contact_compression(c, -0.01);
    for (auto& s : strings) s->bank().set_state(0, 0.0, 1e-3);
    for (int n = 0; n < 64; ++n) cluster.step();
  }
  static bdsm::StringPhysics physics(int i, int modes_per_string) {
    bdsm::StringPhysics sp;
    sp.max_modes = modes_per_string;
    sp.tension_n = bdsm::string_tension_for_f0(sp, 27.5 * std::pow(2.0, i / 30.0));
    return sp;
  }
  // Re-prepare string s with its K_bb scaled (a change of Z the compat benchmarks time).
  void scale_kbb(int s, double f) {
    bdsm::CBString<T>& str = *strings[static_cast<std::size_t>(s)];
    str.set_boundary(str.boundary_mass(), str.boundary_stiffness() * f);
    (void)str.prepare();
  }
};

// The compat path (both trees): one string's K_bb toggles by 1% outside the timed part; the timed
// part is update_string_impedances for it. Arg: contacts (0, 1).
template <class T>
void BM_HostUpdateCompat(benchmark::State& state) {
  bdsm::DenormalGuard guard;
  HostScale<T> hs(32, state.range(0) != 0);
  if (!hs.ok) {
    state.SkipWithError("the host did not prepare");
    return;
  }
  hs.cluster.set_host_refresh_updates(1 << 30);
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
// The sustain pedal through update_string_impedances: every damped string's K_bb toggles by 1%
// outside the timed part. Arg: contacts.
template <class T>
void BM_PedalLiftCompat(benchmark::State& state) {
  bdsm::DenormalGuard guard;
  HostScale<T> hs(32, state.range(0) != 0);
  if (!hs.ok) {
    state.SkipWithError("the host did not prepare");
    return;
  }
  hs.cluster.set_host_refresh_updates(1 << 30);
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

// The block's M Y_H, from the prepared host (H x H, leading dimension H).
template <class T>
std::vector<double> host_block(const bdsm::Cluster<T>& c) {
  const int n = c.host_ports();
  std::vector<double> m(static_cast<std::size_t>(n * n));
  for (int i = 0; i < n; ++i)
    for (int j = 0; j < n; ++j) m[static_cast<std::size_t>(i * n + j)] = c.host_MY(i, j);
  return m;
}

// Bare Sherman-Morrison on row r = 5, alternately dZ = +1% and -1% of Z_r (so the block stays
// put). Arg: H.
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
    bool ok = bdsm::host_rank_one_update(a.data(), n, n, 5, (i & 1) != 0 ? -dz : dz, 1e-3, u.data(), den);
    benchmark::DoNotOptimize(ok);
    benchmark::ClobberMemory();
    ++i;
  }
}
// k sequential Sherman-Morrison updates on rows 0, 3, 6, ... (mod H). Args: H, k.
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
// One Woodbury update of the same k rows (in increasing row order). Args: H, k.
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

// The service end to end: k strings on k distinct rows (string r on row r: the first vertical
// strings of k segments, in two-axis order) get a new Z (alternately +1% and -1%), staged and
// applied at once. Args: H, k, path (1 Sherman-Morrison, 2 Woodbury, 3 refactor, 0 automatic);
// contacts off.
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
  c.set_host_refresh_updates(1 << 30);
  c.set_host_update_method(static_cast<bdsm::HostUpdateMethod>(state.range(2)));
  // One string per row: the first member of each of the first k rows.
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

// The sustain pedal: every damped string's Z changes at once (alternately +1% and -1%), staged
// with set_string_impedance and applied at once, end to end. Arg: contacts.
template <class T>
void BM_PedalLift(benchmark::State& state) {
  bdsm::DenormalGuard guard;
  HostScale<T> hs(32, state.range(0) != 0);
  if (!hs.ok) {
    state.SkipWithError("the host did not prepare");
    return;
  }
  bdsm::Cluster<T>& c = hs.cluster;
  c.set_host_refresh_updates(1 << 30);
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

// The commit hook of BM_StrikeMove: string s's interior port 0 moves to the other of two strike
// points (its weights sin(n pi x), computed beforehand, and psi = x), then the string is
// re-prepared (O(modes)).
template <class T>
struct StrikeHook {
  static constexpr double kX[2] = {0.125, 0.135};
  std::vector<bdsm::CBString<T>*> str;
  std::vector<double> w;  // per string, at off[s]: its weights at kX[0], then at kX[1]
  std::vector<std::size_t> off;
  std::vector<int> next;  // the strike point each string moves to at its next commit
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

// A moved strike point (DESIGN.md Tier B) through the commit hook, applied at once: per iteration
// one vertical string (stepping 37 notes) moves to its other strike point, so its G and interior
// Y0 change and its Z does not. No host row changes; the solver entries of the string's block do
// (the contacts' Schur entries; W and K with a junction on the block). The hook's re-prepare is
// timed. Arg: contacts (HostScale's port capacity holds 159 of them: it registers a hammer port
// per contact).
template <class T>
void BM_StrikeMove(benchmark::State& state) {
  bdsm::DenormalGuard guard;
  HostScale<T> hs(32, state.range(0) != 0);
  if (!hs.ok) {
    state.SkipWithError("the host did not prepare");
    return;
  }
  bdsm::Cluster<T>& c = hs.cluster;
  c.set_host_refresh_updates(1 << 30);
  StrikeHook<T> hook;
  for (const auto& s : hs.strings) {
    const int m = s->bank().modes();
    hook.str.push_back(s.get());
    hook.off.push_back(hook.w.size());
    hook.next.push_back(1);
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
