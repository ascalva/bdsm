#include <benchmark/benchmark.h>

#include "pm/version.hpp"

int main(int argc, char** argv) {
  benchmark::AddCustomContext("pm_version", pm::version());
  benchmark::AddCustomContext("pm_sample_type", pm::sample_type_name());
  benchmark::Initialize(&argc, argv);
  if (benchmark::ReportUnrecognizedArguments(argc, argv)) return 1;
  benchmark::RunSpecifiedBenchmarks();
  benchmark::Shutdown();
  return 0;
}
