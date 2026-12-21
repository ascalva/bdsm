// Compiles pools/'s headers with the core's rules (pools/CMakeLists.txt): every policy's members
// instantiated inside a nonblocking function, so -Wfunction-effects sees each escape, and an escape as
// the pools write one. Nothing here runs: the object is never linked.
#include <atomic>
#include <cstdint>

#include "pm/config.hpp"
#include "pm/pools/escape.hpp"
#include "pm/pools/park_wait.hpp"
#include "pm/rt/sync.hpp"

namespace {

[[maybe_unused]] void check_park_wait(pm::rt::Progress& progress,
                                      const std::atomic<bool>& ready) noexcept PM_NONBLOCKING {
  pm::pools::ParkWait<> wait(nullptr);
  const pm::rt::SwitchPoint at{};
  if (wait.before_claim(at) == pm::rt::ClaimAdvice::claim) wait.unit_boundary(at);
  wait.wait_for(at, [&] { return ready.load(std::memory_order_acquire); }, progress);
  wait.signal(progress);
  wait.relax();
}

// escape.hpp: an escape as the pools write one, RealtimeOff in a nonblocking body between the marks.
PM_POOLS_ESCAPE_BEGIN
[[maybe_unused]] void check_escape(std::atomic<std::uint32_t>& word) noexcept PM_NONBLOCKING {
  [[maybe_unused]] const pm::pools::RealtimeOff off{};
  word.notify_all();
}
PM_POOLS_ESCAPE_END

}  // namespace
