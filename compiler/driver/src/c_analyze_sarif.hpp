#pragma once

#include <span>
#include <string>

#include "summary.hpp"

namespace mosaic::driver {

[[nodiscard]] std::string c_analyze_sarif(std::span<const c_analyze::Summary> summaries);

}
