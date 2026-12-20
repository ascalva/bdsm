// The planted race (ADR-0003 7.4, P1 step P1.1a): two threads write one int with no
// synchronization. Built and registered only under ThreadSanitizer (the tsan preset), whose
// report is the expected failure: ctest passes the test only when the output holds TSan's
// data-race warning (the process then exits with TSan's status, 66).
#include <thread>

namespace {
int g_shared = 0;  // written by both threads: no lock, no atomic, no order between them
}  // namespace

int main() {
  std::thread a([] { g_shared = 1; });
  std::thread b([] { g_shared = 2; });
  a.join();
  b.join();
  return g_shared == 0 ? 1 : 0;
}
