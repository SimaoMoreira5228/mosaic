#pragma once

#include <expected>
#include <string>
#include <string_view>
#include <vector>

#include "summary.hpp"

namespace mosaic::driver {

struct AnalysisInput {
    std::string path;
    c_analyze::Options options;
};

[[nodiscard]] std::expected<std::vector<AnalysisInput>, std::string>
load_compilation_database(std::string_view path);

}
