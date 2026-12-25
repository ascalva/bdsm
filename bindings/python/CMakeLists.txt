# bdsmcore: Python bindings used by tools/ and the pytest suite.
# scikit-build-core provides pybind11 from the build requirements. A plain CMake
# configure (-DBDSM_BUILD_PYTHON=ON) asks the Python environment for its pybind11.
find_package(Python 3.12 COMPONENTS Interpreter Development.Module REQUIRED)
find_package(pybind11 CONFIG QUIET)
if(NOT pybind11_FOUND)
  execute_process(
    COMMAND "${Python_EXECUTABLE}" -m pybind11 --cmakedir
    OUTPUT_VARIABLE _bdsm_pybind11_dir
    OUTPUT_STRIP_TRAILING_WHITESPACE
    RESULT_VARIABLE _bdsm_pybind11_rc)
  if(NOT _bdsm_pybind11_rc EQUAL 0)
    message(FATAL_ERROR "pybind11 not found: run 'uv sync' (or pip install pybind11) first")
  endif()
  find_package(pybind11 CONFIG REQUIRED PATHS "${_bdsm_pybind11_dir}" NO_DEFAULT_PATH)
endif()

pybind11_add_module(bdsmcore MODULE bdsmcore.cpp case_noise.cpp piano.cpp)
# bdsm::pools: the keys' own threads and the fork guard (key_pool.hpp, fork_lock.hpp). Never bdsm::pools_workgroups:
# it links the audio frameworks, which a Python program must not load (tests/python/test_bdsmcore_links.py).
target_link_libraries(bdsmcore PRIVATE bdsm::core bdsm::pools bdsm_warnings)

if(SKBUILD)
  install(TARGETS bdsmcore LIBRARY DESTINATION .)
endif()
