// -- Benchmarks / main: the benchmark program's entry point, which records the build it timed ---------------
// OBJECT:    main() of bdsm_bench, the one program that holds the benchmarks of every bench/bench_*.cpp. It
//            adds two facts about the build to the output, then lets Google Benchmark run what was asked for.
// INVARIANT: the context at the head of every output names the engine's version (bdsm_version) and the audio
//            path's number type (bdsm_sample_type, "double" or "float"); an option the library does not know
//            ends the program with exit code 1 before any benchmark runs.
// ENFORCED:  test: test_rt.cpp's "version and sample type are reported" (the type's name is this build's; of
//            the version only that it is not empty) and test_compare.py's
//            test_two_sample_types_are_not_compared (what the type is read for); that this file adds the two
//            entries is held by nothing.
// SEE:       bench/CMakeLists.txt (the program's sources); bdsm/version.hpp; compare.py (reads
//            bdsm_sample_type); check_counters.py (runs the program as a test); baseline.json (its results on
//            the reference machine, with which later runs are compared).
//
// Why the output must name the type. Most benchmarks here run the audio path's classes on bdsm::sample_t, and
// their names say just that: BM_ModalBank<bdsm::sample_t>/96/2. The default build makes bdsm::sample_t a
// double, the float configuration (the CMake option BDSM_FLOAT) a float. So two runs that did different work
// can carry the same names. compare.py reads the type from both files and compares nothing when they differ.
//
// How it is run. With no options the program times every benchmark. The options are the library's:
// --benchmark_filter=REGEX picks entries by name, --benchmark_min_time=0.2s times each for at least that
// long, --benchmark_out=FILE writes the results as JSON, which is what compare.py reads.

#include <benchmark/benchmark.h>

#include "bdsm/version.hpp"

/// Time the benchmarks the command line asks for: all of them without --benchmark_filter. Exits with 0, or
/// with 1 when an option is not one of the library's.
int main(int argc, char** argv) {
  // Ahead of Initialize, which adds the command line's own entries (--benchmark_context): the library keeps
  // the first entry of a name, so the command line cannot replace these two.
  benchmark::AddCustomContext("bdsm_version", bdsm::version());
  benchmark::AddCustomContext("bdsm_sample_type", bdsm::sample_type_name());
  // Initialize takes the options it knows out of argv; whatever is left it did not know. Without the check, a
  // misspelled --benchmark_filter would time the whole suite.
  benchmark::Initialize(&argc, argv);
  if (benchmark::ReportUnrecognizedArguments(argc, argv)) return 1;
  benchmark::RunSpecifiedBenchmarks();
  benchmark::Shutdown();
  return 0;
}
