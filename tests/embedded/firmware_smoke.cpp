// Bare-metal smoke program for the Cortex-M7 compile job. CI never runs it; it proves the
// core builds with -fno-exceptions -fno-rtti, a static arena and the scalar backend, and
// gives a size report for DESIGN.md's embedded target: one 40-mode string with hammer.
//
// The key runs through its cluster's job path (the P3 plan, P3.3): bound to the serial executor with
// SerialSync, the M7's only policy (ADR-0003 5.7), its process() runs each block as the cluster's jobs
// (at most one control period each), its per-sample work in the job's hooks, inside an executor block
// per audio block, as a front end opens them. So the M7 compile and its symbol check
// (check_symbols.cmake: no pthread, std::thread, atomic wait or 64-bit atomic) see the cluster's job
// as the M7 builds it. A refused binding or job returns a non-zero status (on a board that runs it).
#include "bdsm/assemblies/piano_tables.hpp"
#include "bdsm/assemblies/string_key.hpp"
#include "bdsm/config.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/rt/denormal.hpp"
#include "bdsm/rt/executor.hpp"
#include "bdsm/rt/sync.hpp"

// fp.hpp's fusing rule on this target (ADR-0003 2.6): the build log shows which of the macros
// <cmath> (newlib's math.h) and GCC define; bdsm::fmadd<T> fuses exactly where FP_FAST_FMAF (float)
// or FP_FAST_FMA (double) is defined.
#if defined(FP_FAST_FMA)
#pragma message("fp.hpp on the Cortex-M7: FP_FAST_FMA defined, double fuses")
#else
#pragma message("fp.hpp on the Cortex-M7: FP_FAST_FMA not defined, double does not fuse")
#endif
#if defined(FP_FAST_FMAF)
#pragma message("fp.hpp on the Cortex-M7: FP_FAST_FMAF defined, float fuses")
#else
#pragma message("fp.hpp on the Cortex-M7: FP_FAST_FMAF not defined, float does not fuse")
#endif
#if defined(__FP_FAST_FMA)
#pragma message("fp.hpp on the Cortex-M7: GCC predefines __FP_FAST_FMA")
#else
#pragma message("fp.hpp on the Cortex-M7: GCC does not predefine __FP_FAST_FMA")
#endif
#if defined(__FP_FAST_FMAF)
#pragma message("fp.hpp on the Cortex-M7: GCC predefines __FP_FAST_FMAF")
#else
#pragma message("fp.hpp on the Cortex-M7: GCC does not predefine __FP_FAST_FMAF")
#endif

namespace {
/// A cluster's default capacity but for its participants' scratch: 2^29 doubles, 4 GiB.
constexpr bdsm::Cluster<float>::Capacity huge_scratch() {
  bdsm::Cluster<float>::Capacity c;
  c.participant_scratch = 1 << 29;
  return c;
}
// On this target, whose std::size_t has 32 bits, a capacity whose bytes pass it is refused, not wrapped to
// a few granules that init() would carve and the job overrun (ClusterPlan::scratch_granules).
static_assert(sizeof(std::size_t) == 4, "the Cortex-M7's std::size_t");
static_assert(!bdsm::Cluster<float>::capacity_fits(huge_scratch()));

bdsm::rt::SerialExecutor g_executor;  // before the key, whose end quiesces it (the binding's rule)
bdsm::StaticArena<64 * 1024> g_arena;
bdsm::StringKey<float> g_key;
float g_block[48];
volatile float g_sink = 0.0f;
}  // namespace

int main() {
  bdsm::DenormalGuard guard;
  bdsm::StringKeySpec spec = bdsm::default_piano_key(60, 48000.0);
  spec.unison = 1;
  for (auto& s : spec.strings) s.max_modes = 40;
  if (g_key.init(g_arena, spec) != bdsm::Status::ok) return 1;
  // The key's jobs on the serial executor: its participant bound is the default, one.
  if (g_key.bind_executor<bdsm::rt::SerialSync>(g_executor) != bdsm::Status::ok) return 2;
  g_key.strike_velocity(100);
  for (int block = 0; block < 1000; ++block) {
    // One executor block per audio block; process() splits its 48 samples at the control ticks.
    if (g_executor.begin_block(static_cast<unsigned>(block), 1) != bdsm::Status::ok) return 3;
    g_key.process(g_block, 48);
    g_executor.end_block();
    if (g_key.last_job_status() != bdsm::Status::ok) return 4;
    g_sink = g_block[47];
  }
  // Every block of 48 samples crosses one control tick, so it ran two jobs (32 + 16 samples, then
  // 16 + 32): 2,000 in all.
  return g_executor.generation() == 2000 ? 0 : 5;
}
