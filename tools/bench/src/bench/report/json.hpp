#pragma once

#include <string>

#include "bench/report/report.hpp"

namespace mosaic::bench {

[[nodiscard]] std::string render_json(const Report& report);

}
