#pragma once

#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <string_view>

namespace mosaic::fuzz {

struct Options {
    std::string mosaic;
    std::string cc = "gcc";
    std::string work_directory;
    std::string corpus_directory;
    std::uint64_t seed = 1;
    std::uint64_t count = 100;
    unsigned jobs = 2;
    std::uint64_t c_every = 4;
    std::size_t max_findings_per_class = 3;
    bool minimize = true;
    bool verbose = false;
    bool help = false;
    bool print_only = false;
    std::string evaluate_path;
};

[[nodiscard]] std::expected<Options, std::string>
parse_options(std::span<const std::string_view> arguments);

[[nodiscard]] std::string_view usage_text();

}
