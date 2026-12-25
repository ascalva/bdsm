#include <benchmark/benchmark.h>

#include "bdsm/version.hpp"

int main(int argc, char** argv) {
  benchmark::AddCustomContext("bdsm_version", bdsm::version());
  benchmark::AddCustomContext("bdsm_sample_type", bdsm::sample_type_name());
  benchmark::Initialize(&argc, argv);
  if (benchmark::ReportUnrecognizedArguments(argc, argv)) return 1;
  benchmark::RunSpecifiedBenchmarks();
  benchmark::Shutdown();
  return 0;
}
