#pragma once

#include <string>

#include "bench/report/report.hpp"

namespace mosaic::bench {

[[nodiscard]] std::string render_table(const Report& report);

}
