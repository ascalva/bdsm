include(PmDependencies)
pm_fetch_catch2()
include(Catch)

# One executable per area keeps rebuilds small; every test is registered with ctest.
function(pm_add_test name)
  add_executable(${name} ${ARGN})
  target_link_libraries(${name} PRIVATE pm::core pm_warnings Catch2::Catch2WithMain)
  catch_discover_tests(${name} DISCOVERY_MODE PRE_TEST)
endfunction()

pm_add_test(test_rt test_rt.cpp)
