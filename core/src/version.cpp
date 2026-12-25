#include "bdsm/version.hpp"

#include "bdsm/config.hpp"

#ifndef BDSM_VERSION_STRING
#define BDSM_VERSION_STRING "0.0.0"
#endif

namespace bdsm {

const char* version() noexcept { return BDSM_VERSION_STRING; }

const char* sample_type_name() noexcept { return kDoubleBuild ? "double" : "float"; }

}  // namespace bdsm
