#include "pm/version.hpp"

#include "pm/config.hpp"

#ifndef PM_VERSION_STRING
#define PM_VERSION_STRING "0.0.0"
#endif

namespace pm {

const char* version() noexcept { return PM_VERSION_STRING; }

const char* sample_type_name() noexcept { return kDoubleBuild ? "double" : "float"; }

}  // namespace pm
