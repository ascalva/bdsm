# Third-party dependencies named in DESIGN.md, pinned by version and hash.
# The core links none of them.
#
# The pinned tarballs always win: these declarations take no FIND_PACKAGE_ARGS and set
# FETCHCONTENT_TRY_FIND_PACKAGE_MODE to NEVER (read when FetchContent_Declare runs), so
# FetchContent_MakeAvailable never calls find_package for them, also when a user sets the
# mode to ALWAYS. A Catch2 or Google Benchmark installed on the system (Homebrew,
# CMAKE_PREFIX_PATH) cannot replace the hash-checked download.
#
# Offline builds: set FETCHCONTENT_SOURCE_DIR_CATCH2 and FETCHCONTENT_SOURCE_DIR_BENCHMARK
# to extracted copies of these exact versions. FetchContent then uses those directories
# without downloading (and without the hash check).
include(FetchContent)

macro(pm_fetch_catch2)
  # block() keeps the mode local; catch2_SOURCE_DIR reaches the caller (extras/ below).
  block(SCOPE_FOR VARIABLES PROPAGATE catch2_SOURCE_DIR)
    set(FETCHCONTENT_TRY_FIND_PACKAGE_MODE NEVER)
    FetchContent_Declare(Catch2
      URL https://github.com/catchorg/Catch2/archive/refs/tags/v3.16.1.tar.gz
      URL_HASH SHA256=d16bd1b8b2364918bd472cb216394acb93bde6784890df0d91bccfb3f28d777d
      DOWNLOAD_EXTRACT_TIMESTAMP TRUE
      SYSTEM)
    FetchContent_MakeAvailable(Catch2)
  endblock()
  # catch_discover_tests() lives in Catch2's extras/ directory.
  list(APPEND CMAKE_MODULE_PATH "${catch2_SOURCE_DIR}/extras")
endmacro()

function(pm_fetch_benchmark)
  if(TARGET benchmark::benchmark)
    return()
  endif()
  set(FETCHCONTENT_TRY_FIND_PACKAGE_MODE NEVER)  # function scope: these two declarations only
  set(BENCHMARK_ENABLE_TESTING OFF CACHE BOOL "" FORCE)
  set(BENCHMARK_ENABLE_GTEST_TESTS OFF CACHE BOOL "" FORCE)
  set(BENCHMARK_ENABLE_INSTALL OFF CACHE BOOL "" FORCE)
  set(BENCHMARK_INSTALL_DOCS OFF CACHE BOOL "" FORCE)
  set(BENCHMARK_ENABLE_WERROR OFF CACHE BOOL "" FORCE)
  FetchContent_Declare(benchmark
    URL https://github.com/google/benchmark/archive/refs/tags/v1.10.0.tar.gz
    URL_HASH SHA256=acc5c7c0fbed855c4aaa2d7c3c36fb82b0c15c28f4e151e3f679c2fc0aa404af
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    SYSTEM)
  FetchContent_MakeAvailable(benchmark)
endfunction()
