include(PmDependencies)
pm_fetch_benchmark()

add_executable(pm_bench bench_main.cpp bench_rt.cpp bench_core.cpp)
target_link_libraries(pm_bench PRIVATE pm::core pm_warnings benchmark::benchmark)
