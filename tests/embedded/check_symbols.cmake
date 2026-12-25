# The Cortex-M7's symbol check (the P3 plan, P3.2; ADR-0003 5.7): a binary built for the M7 holds no
# pthread, std::thread, atomic-wait or 64-bit atomic library symbol, defined or undefined. Under
# BDSM_EMBEDDED the job protocol instantiates SerialSync only: no JobSlots, no 64-bit atomic (ARMv7E-M has
# no 64-bit exclusive pair, and newlib no libatomic), no thread and no atomic wait.
#
#   cmake -DNM=<nm> -DFILE=<binary> -P check_symbols.cmake
#
# The embedded-m7 build runs it after linking each firmware ELF (tests/embedded/CMakeLists.txt); the
# host runs it on its build of the job smoke (tests/cpp/CMakeLists.txt, embedded_job_host_symbols), where
# a ThreadSanitizer build's 64-bit atomic hooks (__tsan_atomic64_*) would name a 64-bit atomic too.
if(NOT NM OR NOT FILE)
  message(FATAL_ERROR "check_symbols.cmake needs -DNM=<nm> -DFILE=<binary>")
endif()
execute_process(COMMAND "${NM}" "${FILE}" OUTPUT_VARIABLE listing ERROR_VARIABLE err RESULT_VARIABLE rc)
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "${NM} ${FILE} failed (${rc}): ${err}")
endif()
# Mangled and C names, with or without the leading underscore Mach-O adds:
#   pthread_*; std::thread (libstdc++ _ZNSt6thread, libc++ _ZNSt3__16thread); atomic wait and notify
#   (libstdc++'s __atomic_wait_address, __waiter_pool, __platform_wait/notify; libc++'s
#   __libcpp_atomic_wait, __cxx_atomic_notify, __libcpp_atomic_monitor; the futex and ulock calls
#   under them); 64-bit atomic library calls (__atomic_*_8, __sync_*_8, the size-generic __atomic_load,
#   __atomic_store, __atomic_exchange, __atomic_compare_exchange; TSan's __tsan_atomic64_*).
set(forbidden
    "pthread"
    "St6thread"
    "St3__16thread"
    "__atomic_wait"
    "__waiter_pool"
    "__platform_wait"
    "__platform_notify"
    "__libcpp_atomic_wait"
    "__cxx_atomic_notify"
    "__libcpp_atomic_monitor"
    "futex"
    "__ulock_"
    "__atomic_[a-z_]+_8$"
    "__sync_[a-z_]+_8$"
    "__atomic_(load|store|exchange|compare_exchange)$"
    "__tsan_atomic64_")
string(REPLACE ";" "," listing "${listing}")  # no symbol holds a ',', and the lines become a list
string(REPLACE "\n" ";" lines "${listing}")
list(LENGTH lines count)
set(found "")
foreach(line IN LISTS lines)
  string(REGEX REPLACE "^.* " "" name "${line}")  # the symbol: nm's last field
  foreach(pattern IN LISTS forbidden)
    if(name MATCHES "${pattern}")
      list(APPEND found "${name} (${pattern})")
      break()
    endif()
  endforeach()
endforeach()
get_filename_component(base "${FILE}" NAME)
if(found)
  list(JOIN found "\n  " text)
  message(FATAL_ERROR "${base}: symbols the Cortex-M7 build must not hold:\n  ${text}")
endif()
message(STATUS "${base}: ${count} symbols, none of pthread, std::thread, atomic wait or a 64-bit atomic")
