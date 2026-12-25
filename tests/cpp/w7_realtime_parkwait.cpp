// -- Tests / The mutant W7: a real-time pool instantiated with a policy that parks must not compile ---------
// OBJECT:    one instantiation of RealtimePool<ParkWait<>> (pools/include/bdsm/pools/block_pool.hpp), the
//            object w7_realtime_parkwait, outside `all`: the P6 plan's mutant W7, a negative compile check.
// INVARIANT: this file never compiles: RealtimePool static_asserts that its policy is real time, and
//            ParkWait parks (kRealtime false), so the static_assert fires with its message.
// ENFORCED:  test: ctest's mutant_W7_compile builds the object and passes only if the build's output
//            carries the static_assert's message ("a real-time pool runs a real-time wait policy"), so a
//            build that fails for another reason fails the test (tests/cpp/CMakeLists.txt).
// SEE:       block_pool.hpp's RealtimePool and block_pool_detail::RealtimeCheck; park_wait.hpp (ParkWait's
//            kRealtime); ADR-0003 5.2's protocol note of 2026-12-19, question 2(a) (parks never on the
//            real-time path).
//
// Why a compile that must fail. The real-time path never parks inside a block (ADR-0003 5.2's protocol
// note): its pool static-asserts a real-time policy, so the mistake of binding a real-time pool to
// ParkWait cannot be written. A test that the static_assert exists and fires is a build of this file
// that must fail, for that reason only.

#include "bdsm/pools/block_pool.hpp"
#include "bdsm/pools/park_wait.hpp"

/// The instantiation that must not compile.
[[maybe_unused]] static int w7_max_participants() {
  bdsm::pools::RealtimePool<bdsm::pools::ParkWait<>> pool(2);
  return pool.max_participants();
}
