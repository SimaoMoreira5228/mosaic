#pragma once

#include <string>

#include "diagnostics.hpp"
#include "source_map.hpp"

namespace mosaic::driver {

[[nodiscard]] std::string
diagnostics_sarif(const base::Diagnostics& diagnostics, const base::SourceMap& sources);

}
