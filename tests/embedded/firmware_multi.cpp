// Bare-metal smoke of several clusters in one job for the Cortex-M7 compile job (ADR-0003 5.2's amendment;
// the P3 plan, P3.5). Three keys that share nothing, each on a board and an arena of its own, step in one
// job of the serial executor with SerialSync, the M7's only policy (ADR-0003 5.7): the first per sample, as
// the job's main cluster; the second per sample too, its driver a claimed sub-block unit; the third whole, by
// a unit that calls its process(). So the M7 compile, its link and its symbol check (check_symbols.cmake: no
// pthread, std::thread, atomic wait or 64-bit atomic) see bdsm::MultiClusterJob as the M7 builds it. CI never
// runs it on the M7. The host builds and runs it (tests/cpp/CMakeLists.txt, firmware_multi_host): the three
// keys are one key three times, so the three outputs must be the same bits, and a twin's that steps alone
// (exit status 0).
#include <cstring>

#include "bdsm/assemblies/piano_tables.hpp"
#include "bdsm/assemblies/string_key.hpp"
#include "bdsm/config.hpp"
#include "bdsm/junctions/multi_cluster_job.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/rt/denormal.hpp"
#include "bdsm/rt/executor.hpp"
#include "bdsm/rt/sync.hpp"

namespace {

using Key = bdsm::StringKey<float>;

constexpr int kKeys = 3;     ///< the job's keys: two per sample, the last whole
constexpr int kBlock = 32;   ///< samples per job: a control period
constexpr int kBlocks = 64;  ///< jobs the program runs

/// The third key's unit (bdsm::WholeJobUnit): its serial process() for the job's samples.
struct WholeKey {
  Key* key = nullptr;    ///< the key it steps
  float* out = nullptr;  ///< where the job's samples go
  template <bool Audit>
  void run(int samples) noexcept BDSM_NONBLOCKING {
    key->process<Audit>(out, samples);
  }
  /// Nothing to mix: main() compares the keys' outputs.
  template <bool Audit>
  void after_job(int /*samples*/) noexcept BDSM_NONBLOCKING {}
};

bdsm::rt::SerialExecutor g_executor;               // before the keys and the job, whose ends quiesce it
bdsm::StaticArena<48 * 1024> g_arenas[kKeys + 1];  // a key's each, the twin's last
Key g_keys[kKeys + 1];                             // the job's, then the twin, which steps alone
bdsm::StaticArena<16 * 1024> g_job_arena;          // the job's records and plan
bdsm::MultiClusterJob<float> g_job;                // after the keys: it lets them go before they go
WholeKey g_whole;                                  // the third key's unit
float g_out[kKeys + 1][kBlock];                    // a block of each

/// One key: MIDI 60, one string per polarization of at most 40 modes, as firmware_smoke.cpp's.
bdsm::StringKeySpec key_spec() {
  bdsm::StringKeySpec spec = bdsm::default_piano_key(60, 48000.0);
  spec.unison = 1;
  for (auto& s : spec.strings) s.max_modes = 40;
  return spec;
}

}  // namespace

int main() {
  bdsm::DenormalGuard guard;
  // 1. The keys, all alike, and the job's room for them.
  for (int k = 0; k <= kKeys; ++k)
    if (g_keys[k].init(g_arenas[k], key_spec()) != bdsm::Status::ok) return 1;
  bdsm::MultiClusterJob<float>::Capacity cap;
  cap.whole = 1;
  cap.add(g_keys[0].cluster().capacity()).add(g_keys[1].cluster().capacity());
  if (g_job.init(g_job_arena, cap) != bdsm::Status::ok) return 2;
  // 2. The job: two keys per sample, the third whole.
  g_whole = {&g_keys[2], g_out[2]};
  if (g_keys[0].join(g_job) != 0 || g_keys[1].join(g_job) != 1) return 3;
  if (!g_keys[2].join_whole(g_job, &g_whole)) return 4;
  if (g_job.prepare() != bdsm::Status::ok) return 5;
  if (g_job.bind_executor<bdsm::rt::SerialSync>(g_executor) != bdsm::Status::ok) return 6;
  for (Key& k : g_keys) k.strike_velocity(100);
  // 3. Jobs of a control period, one per executor block, beside the twin's process().
  for (int b = 0; b < kBlocks; ++b) {
    if (g_executor.begin_block(static_cast<unsigned>(b), 1) != bdsm::Status::ok) return 7;
    g_keys[0].open_job(g_out[0]);
    g_keys[1].open_job(g_out[1]);
    if (g_job.run_job<false>(kBlock, 1) != bdsm::Status::ok) return 8;
    g_executor.end_block();
    g_keys[kKeys].process(g_out[kKeys], kBlock);
    for (int k = 0; k < kKeys; ++k)
      if (std::memcmp(g_out[k], g_out[kKeys], sizeof(g_out[k])) != 0) return 9;
  }
  return g_executor.generation() == kBlocks ? 0 : 10;
}
