// Bare-metal smoke program for the Cortex-M7 compile job. It is never run in
// CI; it proves the core builds with -fno-exceptions -fno-rtti, a static arena
// and the scalar backend, and gives a size report.
#include "pm/config.hpp"
#include "pm/rt/arena.hpp"
#include "pm/rt/denormal.hpp"
#include "pm/simd/simd.hpp"
#include "pm/version.hpp"

namespace {
pm::StaticArena<16 * 1024> g_arena;
volatile float g_sink = 0.0f;
}  // namespace

int main() {
  pm::DenormalGuard guard;
  auto a = g_arena.alloc<float>(64);
  auto b = g_arena.alloc<float>(64);
  for (std::size_t i = 0; i < a.size(); ++i) {
    a[i] = static_cast<float>(i);
    b[i] = 1.0f;
  }
  g_sink = pm::simd::dot(a.data(), b.data(), a.size());
  return pm::version()[0] == '\0' ? 1 : 0;
}
