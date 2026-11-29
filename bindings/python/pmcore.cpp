// pmcore: Python bindings for the core. The plugin layer and these bindings only
// translate; all DSP lives in core/.
#include <pybind11/pybind11.h>

#include "pm/config.hpp"
#include "pm/version.hpp"

namespace py = pybind11;

PYBIND11_MODULE(pmcore, m) {
  m.doc() = "Physical-modeling engine core (pm) bindings";
  m.def("version", &pm::version, "Engine version string");
  m.def("sample_type", &pm::sample_type_name, "Audio-path sample type of this build");
  m.attr("CONTROL_PERIOD") = pm::kControlPeriod;
}
