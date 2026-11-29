# Shared compiler settings.
#
#   pm_warnings     - warning set for every first-party target
#   pm_core_rules   - core-only rules: no exceptions, no RTTI
#   pm_sanitizers   - flags selected by PM_SANITIZE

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
  if(PM_WERROR)
    target_compile_options(pm_warnings INTERFACE -Werror)
  endif()
endif()

add_library(pm_core_rules INTERFACE)
if(MSVC)
  target_compile_options(pm_core_rules INTERFACE /GR- /EHs-c-)
  target_compile_definitions(pm_core_rules INTERFACE _HAS_EXCEPTIONS=0)
else()
  target_compile_options(pm_core_rules INTERFACE -fno-exceptions -fno-rtti)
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
