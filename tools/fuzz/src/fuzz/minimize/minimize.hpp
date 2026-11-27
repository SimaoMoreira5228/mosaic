#pragma once

#include <cstddef>
#include <functional>
#include <string>
#include <vector>

namespace mosaic::fuzz {

using StillFails = std::function<bool(const std::vector<std::string>&)>;

struct MinimizeBudget {
    std::size_t max_runs = 400;
};

[[nodiscard]] std::vector<std::string> minimize_lines(
    std::vector<std::string> lines,
    std::size_t protected_prefix,
    const StillFails& still_fails,
    const MinimizeBudget& budget
);

}
