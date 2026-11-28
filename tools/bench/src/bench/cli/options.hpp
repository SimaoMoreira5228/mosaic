#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "bench/runner/runner.hpp"

namespace mosaic::bench {

struct Options {
    std::optional<std::string> json_path;
    std::optional<std::string> check_path;
    std::optional<std::string> update_path;
    double tolerance = 0.02;
    RunConfig run;
    std::size_t synthetic_lines = 100000;
    std::size_t example_repeats = 40;
    std::uint64_t seed = 0x4D6F7361696355ULL;
    std::vector<std::string> program_directories;
    bool package = false;
    bool help = false;
};

[[nodiscard]] std::expected<Options, std::string>
parse_options(std::span<const std::string_view> arguments);

[[nodiscard]] std::string_view usage_text();

}
