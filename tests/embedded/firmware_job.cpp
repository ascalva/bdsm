// Bare-metal smoke of the job protocol for the Cortex-M7 compile job (the P3 plan, P3.2; ADR-0003 5.7).
// A synthetic job of two per-sample clusters (the main one, which participant 0 drives, and one whose
// driver is a sub-block unit), a trailing unit reading the second's captures and a plain sub-block unit,
// with the three claim scopes (phase, sample, sub-block) and a pass count the data decide, runs through
// SerialExecutor with SerialSync on a static arena: the executor's and the plan's code instantiated as
// the M7 builds them, SerialSync only (no JobSlots, no 64-bit atomic, no thread, no atomic wait; the
// protocol's words are not carved). CI never runs it on the M7: embedded-m7 compiles and links it (newlib
// has no libatomic, so an instantiated 64-bit atomic fails the link) and check_symbols.cmake reads its
// symbols. The host builds it too, with BDSM_EMBEDDED for this file alone (tests/cpp/CMakeLists.txt,
// embedded_job_host), and runs it: the job's bits must be those of the same units run directly in
// SerialSync's order (exit status 0), so the M7's job path is exercised on every host build.
#include <array>
#include <cstdint>
#include <cstring>

#include "bdsm/config.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/rt/executor.hpp"
#include "bdsm/rt/job.hpp"
#include "bdsm/rt/sync.hpp"

#if !defined(BDSM_EMBEDDED)
#error "firmware_job.cpp is the Cortex-M7's job smoke: it builds with BDSM_EMBEDDED"
#endif

namespace {

/// One per-sample cluster in float: rows (phase scope), a sample-scope table opened and continued, then
/// one to three passes (phase scope) as its data decide, each followed by a serial reduction; then the
/// sample's capture. Every unit writes only its own entries; the step folds in index order.
struct Cluster {
  static constexpr int kRows = 4;
  static constexpr int kPassUnits = 2;
  static constexpr int kSampleUnits = 2;
  static constexpr int kMaxPasses = 3;
  enum Kind : int { kRowsPhase = 0, kPass = 1, kOpen = 2, kContinue = 3 };

  std::array<float, kRows> x{};
  std::array<float, kPassUnits> w{};
  std::array<float, kSampleUnits> y{}, z{};
  std::array<float, bdsm::kControlPeriod> ring{};
  float a = 0.0F, b = 0.0F, c = 0.0F, d = 0.0F;
  int target = 0, done = 0;

  std::array<bdsm::rt::UnitSpec, kRows> rows_spec{};
  std::array<bdsm::rt::UnitSpec, kPassUnits> pass_spec{};
  std::array<bdsm::rt::UnitSpec, kSampleUnits> sample_spec{};
  std::array<bdsm::rt::TableSpec, 3> tables{};
  std::array<bdsm::rt::PhaseSpec, 4> phases{};

  void build(float seed) noexcept {
    for (int r = 0; r < kRows; ++r) x[static_cast<std::size_t>(r)] = seed + 0.25F * static_cast<float>(r);
    for (std::uint32_t u = 0; u < kRows; ++u) rows_spec[u] = {u, u + 1};
    for (std::uint32_t u = 0; u < kPassUnits; ++u) pass_spec[u] = {u, u + 1};
    for (std::uint32_t u = 0; u < kSampleUnits; ++u) sample_spec[u] = {u, u + 1};
    tables[0] = {bdsm::rt::ClaimScope::phase, rows_spec};
    tables[1] = {bdsm::rt::ClaimScope::phase, pass_spec};
    tables[2] = {bdsm::rt::ClaimScope::sample, sample_spec};
    phases[kRowsPhase] = {0, &Cluster::rows, this, bdsm::rt::PhaseRole::claims};
    phases[kPass] = {1, &Cluster::pass, this, bdsm::rt::PhaseRole::claims};
    phases[kOpen] = {2, &Cluster::open, this, bdsm::rt::PhaseRole::claims};
    phases[kContinue] = {2, &Cluster::cont, this, bdsm::rt::PhaseRole::continues};
  }
  [[nodiscard]] bdsm::rt::ClusterSpec spec() noexcept {
    return {&Cluster::step, this, kRows, 3 + kMaxPasses, tables, phases};
  }

  template <std::size_t N>
  static float fold(const std::array<float, N>& v) noexcept {
    float s = 0.0F;
    for (const float e : v) s += e;
    return s;
  }
  static int step(void* ctx, int sample, int stage, int /*participant*/) noexcept BDSM_NONBLOCKING {
    auto& k = *static_cast<Cluster*>(ctx);
    switch (stage) {
      case 0:
        k.a = fold(k.x) * 1e-3F + 0.1F;
        return kRowsPhase;
      case 1:
        k.b = fold(k.x) * 0.5F;
        return kOpen;
      case 2:
        k.c = fold(k.y) * 0.25F;
        return kContinue;
      case 3: {
        k.d = fold(k.z) + fold(k.w) * 0.125F;
        std::uint32_t bits = 0;
        std::memcpy(&bits, &k.d, sizeof bits);
        k.target = 1 + static_cast<int>((bits >> 12U) % kMaxPasses);
        k.done = 0;
        break;
      }
      default:
        k.d = k.d * 0.5F + fold(k.w) * 1e-2F;  // the pass's serial reduction
        break;
    }
    if (k.done < k.target) {
      ++k.done;
      return kPass;
    }
    k.ring[static_cast<std::size_t>(sample)] = fold(k.x) + fold(k.y) * 0.25F + fold(k.z) * 0.125F;
    return bdsm::rt::kSampleEnd;
  }
  static void rows(void* ctx, std::uint32_t u, int /*participant*/) noexcept BDSM_NONBLOCKING {
    auto& k = *static_cast<Cluster*>(ctx);
    k.x[u] = k.x[u] * 0.999F + k.a * static_cast<float>(u + 1) * 1e-3F;
  }
  static void pass(void* ctx, std::uint32_t u, int /*participant*/) noexcept BDSM_NONBLOCKING {
    auto& k = *static_cast<Cluster*>(ctx);
    k.w[u] = k.w[u] * 0.75F + k.d * static_cast<float>(u + 1) * 1e-3F;
  }
  static void open(void* ctx, std::uint32_t u, int /*participant*/) noexcept BDSM_NONBLOCKING {
    auto& k = *static_cast<Cluster*>(ctx);
    k.y[u] = k.b * static_cast<float>(u + 1) + k.z[u] * 0.25F;
  }
  static void cont(void* ctx, std::uint32_t u, int /*participant*/) noexcept BDSM_NONBLOCKING {
    auto& k = *static_cast<Cluster*>(ctx);
    k.z[u] = k.y[u] * 0.5F + k.c * 1e-2F * static_cast<float>(u + 1);
  }
};

/// The job's output, which participant 0 mixes the sub-block units' outputs into, in plan order.
using Mix = std::array<float, bdsm::kControlPeriod>;

/// A trailing unit: its cluster's captures in sample order.
struct Trailer {
  const Cluster* cluster = nullptr;
  Mix* mixed = nullptr;
  float state = 0.0F;
  Mix out{};
  static void run(void* ctx, int sample, int /*participant*/) noexcept BDSM_NONBLOCKING {
    auto& t = *static_cast<Trailer*>(ctx);
    t.state = t.state * 0.5F + t.cluster->ring[static_cast<std::size_t>(sample)];
    t.out[static_cast<std::size_t>(sample)] = t.state;
  }
  static void mix(void* ctx, int samples, int /*participant*/) noexcept BDSM_NONBLOCKING {
    auto& t = *static_cast<Trailer*>(ctx);
    for (int i = 0; i < samples; ++i)
      (*t.mixed)[static_cast<std::size_t>(i)] += t.out[static_cast<std::size_t>(i)];
  }
};

/// A plain sub-block unit: a voice that synchronizes with no cluster.
struct Voice {
  Mix* mixed = nullptr;
  float phase = 0.0F;
  Mix out{};
  static void run(void* ctx, int samples, int /*participant*/) noexcept BDSM_NONBLOCKING {
    auto& v = *static_cast<Voice*>(ctx);
    for (int i = 0; i < samples; ++i) {
      v.phase = v.phase * 0.999F + 0.01F;
      v.out[static_cast<std::size_t>(i)] = v.phase * 0.5F;
    }
  }
  static void mix(void* ctx, int samples, int /*participant*/) noexcept BDSM_NONBLOCKING {
    auto& v = *static_cast<Voice*>(ctx);
    for (int i = 0; i < samples; ++i)
      (*v.mixed)[static_cast<std::size_t>(i)] += v.out[static_cast<std::size_t>(i)] * 0.5F;
  }
};

/// The synthetic job's state and spec: cluster 0 (participant 0's), cluster 1 with its driver and
/// trailing unit, the voice; sub-block units in plan order: the driver, the trailing unit, the voice.
struct Job {
  std::array<Cluster, 2> clusters{};
  Trailer trailer{};
  Voice voice{};
  Mix mixed{};
  std::array<bdsm::rt::ClusterSpec, 2> cluster_specs{};
  std::array<bdsm::rt::SubBlockSpec, 3> subblocks{};

  void build() noexcept {
    clusters[0].build(0.5F);
    clusters[1].build(-0.75F);
    trailer.cluster = &clusters[1];
    trailer.mixed = &mixed;
    voice.mixed = &mixed;
    cluster_specs = {clusters[0].spec(), clusters[1].spec()};
    subblocks[0] = {bdsm::rt::SubBlockKind::driver, 1, nullptr, nullptr, nullptr, nullptr};
    subblocks[1] = {bdsm::rt::SubBlockKind::trailing, 1, nullptr, &Trailer::run, &trailer, &Trailer::mix};
    subblocks[2] = {bdsm::rt::SubBlockKind::plain, 0, &Voice::run, nullptr, &voice, &Voice::mix};
  }
  [[nodiscard]] bdsm::rt::JobSpec spec() const noexcept { return {1, cluster_specs, subblocks}; }

  /// The same units run directly, in SerialSync's order (the main driver, then the claimable drivers,
  /// then the other sub-block units in plan order, then the mixes): the reference the plan must meet.
  void direct(int samples) noexcept {
    for (Cluster& k : clusters) {
      for (int s = 0; s < samples; ++s) {
        for (int stage = 0;; ++stage) {
          const int kind = Cluster::step(&k, s, stage, 0);
          if (kind == bdsm::rt::kSampleEnd) break;
          const bdsm::rt::PhaseSpec& ph = k.phases[static_cast<std::size_t>(kind)];
          const auto units = static_cast<std::uint32_t>(k.tables[ph.table].units.size());
          for (std::uint32_t u = 0; u < units; ++u) ph.fn(ph.ctx, u, 0);
        }
      }
    }
    for (int s = 0; s < samples; ++s) Trailer::run(&trailer, s, 0);
    Voice::run(&voice, samples, 0);
    Trailer::mix(&trailer, samples, 0);
    Voice::mix(&voice, samples, 0);
  }
};

// The state's bytes, field by field (no padding is compared).
bool same(const Job& p, const Job& q) noexcept {
  bool ok = true;
  for (std::size_t c = 0; c < p.clusters.size(); ++c) {
    const Cluster& a = p.clusters[c];
    const Cluster& b = q.clusters[c];
    ok = ok && std::memcmp(a.x.data(), b.x.data(), sizeof a.x) == 0 &&
         std::memcmp(a.w.data(), b.w.data(), sizeof a.w) == 0 &&
         std::memcmp(a.y.data(), b.y.data(), sizeof a.y) == 0 &&
         std::memcmp(a.z.data(), b.z.data(), sizeof a.z) == 0 &&
         std::memcmp(a.ring.data(), b.ring.data(), sizeof a.ring) == 0 &&
         std::memcmp(&a.d, &b.d, sizeof a.d) == 0;
  }
  return ok && std::memcmp(p.trailer.out.data(), q.trailer.out.data(), sizeof p.trailer.out) == 0 &&
         std::memcmp(p.voice.out.data(), q.voice.out.data(), sizeof p.voice.out) == 0 &&
         std::memcmp(p.mixed.data(), q.mixed.data(), sizeof p.mixed) == 0;
}

bdsm::StaticArena<16 * 1024> g_arena;
Job g_job;
Job g_direct;
volatile int g_sink = 0;

}  // namespace

int main() {
  g_job.build();
  g_direct.build();
  if (bdsm::rt::JobPlan::required_bytes(g_job.spec()) > g_arena.capacity()) return 2;
  bdsm::rt::SerialExecutor executor;  // before the plan, which quiesces it when it goes
  bdsm::rt::JobPlan plan;
  if (plan.init(g_arena, g_job.spec()) != bdsm::Status::ok) return 3;
  if (plan.bind<bdsm::rt::SerialSync>(executor) != bdsm::Status::ok) return 4;
  std::uint64_t t = 0;
  for (int k = 0; k < 256; ++k) {
    const int left = bdsm::kControlPeriod - static_cast<int>(t % bdsm::kControlPeriod);
    const int n = 1 + (k * 7 + 3) % left;
    g_job.mixed.fill(0.0F);
    g_direct.mixed.fill(0.0F);
    if (executor.begin_block(static_cast<std::uint64_t>(k), 1) != bdsm::Status::ok) return 5;
    const bdsm::Status s = plan.run(n, 1, t);
    executor.end_block();
    if (s != bdsm::Status::ok || plan.last_fault() != bdsm::Status::ok) return 6;
    g_direct.direct(n);
    if (!same(g_job, g_direct)) return 7;
    t += static_cast<std::uint64_t>(n);
    g_sink = static_cast<int>(g_job.mixed[0] * 1000.0F);
  }
  return 0;
}
