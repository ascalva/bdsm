// Compiles pools/'s headers with the core's rules (pools/CMakeLists.txt): every policy's members
// instantiated inside a nonblocking function, so -Wfunction-effects sees each escape.
#include <atomic>

#include "pm/config.hpp"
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

}  // namespace
