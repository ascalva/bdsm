# Shared compiler settings.
#
#   pm_warnings     - warning set for every first-party target
#   pm_core_rules   - core-only rules: no exceptions, no RTTI
#   pm_sanitizers   - flags selected by PM_SANITIZE

include(CheckCXXCompilerFlag)

add_library(pm_warnings INTERFACE)
if(MSVC)
  target_compile_options(pm_warnings INTERFACE /W4 /permissive- /Zc:__cplusplus /utf-8 /wd4324)
  if(PM_WERROR)
    target_compile_options(pm_warnings INTERFACE /WX)
  endif()
else()
  target_compile_options(pm_warnings INTERFACE
    -Wall -Wextra -Wpedantic -Wshadow -Wcast-align -Wnon-virtual-dtor
    -Wimplicit-fallthrough -Wnull-dereference -Wdouble-promotion)
  # Clang 20+: check PM_NONBLOCKING ([[clang::nonblocking]]) at compile time, in every
  # instantiation a target compiles (allocation, static locals, locks, calls to functions
  # not known to be nonblocking). -Wall does not enable it; PM_WERROR makes it an error.
  if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    check_cxx_compiler_flag(-Wfunction-effects PM_HAS_WFUNCTION_EFFECTS)
    if(PM_HAS_WFUNCTION_EFFECTS)
      target_compile_options(pm_warnings INTERFACE -Wfunction-effects)
    endif()
  endif()
  if(PM_WERROR)
    target_compile_options(pm_warnings INTERFACE -Werror)
  endif()
endif()

add_library(pm_core_rules INTERFACE)
if(MSVC)
  # /wd4577: cl warns C4577 ("'noexcept' used with no exception handling mode specified") on
  # a noexcept function compiled without C++ exception handling, and the core is noexcept
  # throughout. With /EHs-c- given explicitly, MSVC 19.52 (windows-2025, at de55400) built
  # pm_core without it; the flag keeps /WX from failing the core on it, as in LLVM's
  # no-exception MSVC build. core/CMakeLists.txt removes CMake's default /EHsc from the
  # core's flags, so /EHs-c- no longer overrides it (D9025, twice per core file in that run).
  target_compile_options(pm_core_rules INTERFACE /GR- /EHs-c- /wd4577)
  target_compile_definitions(pm_core_rules INTERFACE _HAS_EXCEPTIONS=0)
else()
  target_compile_options(pm_core_rules INTERFACE -fno-exceptions -fno-rtti)
endif()

# pm_fp_rules: floating-point contraction is decided per source expression, so equal
# expressions give equal results in every function that inlines them, and code that runs the
# same arithmetic on two paths (the M3 contiguous-mode layout and the per-bank path) can stay
# bit-identical. Clang does this by default (-ffp-contract=on: an expression's a * b + c may
# become one FMA, decided in the front end). GCC contracts late and across statements (its
# default, fast), and fused one expression differently in two kernels (the free increment
# -(c_q (q + h v) + delta v): c_q (q + h v) in one, delta v in the other); without FMA
# hardware (x86-64 without -mfma) nothing contracts anyway. So GCC builds do not contract at
# all: the arithmetic the x86-64 builds already run.
add_library(pm_fp_rules INTERFACE)
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
  target_compile_options(pm_fp_rules INTERFACE -ffp-contract=off)
endif()

add_library(pm_sanitizers INTERFACE)
if(PM_SANITIZE)
  if(MSVC)
    if("address" IN_LIST PM_SANITIZE)
      target_compile_options(pm_sanitizers INTERFACE /fsanitize=address)
    endif()
  else()
    list(JOIN PM_SANITIZE "," _pm_san)
    target_compile_options(pm_sanitizers INTERFACE -fsanitize=${_pm_san} -fno-omit-frame-pointer)
    target_link_options(pm_sanitizers INTERFACE -fsanitize=${_pm_san})
    if("undefined" IN_LIST PM_SANITIZE)
      target_compile_options(pm_sanitizers INTERFACE -fno-sanitize-recover=undefined)
    endif()
  endif()
endif()
