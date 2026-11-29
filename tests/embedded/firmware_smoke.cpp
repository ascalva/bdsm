// Bare-metal smoke program for the Cortex-M7 compile job. CI never runs it; it proves the
// core builds with -fno-exceptions -fno-rtti, a static arena and the scalar backend, and
// gives a size report for DESIGN.md's embedded target: one 40-mode string with hammer.
#include "pm/assemblies/piano_tables.hpp"
#include "pm/assemblies/string_key.hpp"
#include "pm/config.hpp"
#include "pm/rt/arena.hpp"
#include "pm/rt/denormal.hpp"

namespace {
pm::StaticArena<64 * 1024> g_arena;
pm::StringKey<float> g_key;
float g_block[48];
volatile float g_sink = 0.0f;
}  // namespace

int main() {
  pm::DenormalGuard guard;
  pm::StringKeySpec spec = pm::default_piano_key(60, 48000.0);
  spec.unison = 1;
  for (auto& s : spec.strings) s.max_modes = 40;
  if (g_key.init(g_arena, spec) != pm::Status::ok) return 1;
  g_key.strike_velocity(100);
  for (int block = 0; block < 1000; ++block) {
    g_key.process(g_block, 48);
    g_sink = g_block[47];
  }
  return 0;
}
