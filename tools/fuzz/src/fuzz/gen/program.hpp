#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace mosaic::fuzz {

struct GeneratorSettings {
    int clean_percent = 35;
    int max_misuse_percent = 15;
};

struct GeneratedProgram {
    std::vector<std::string> lines;
    std::size_t prelude_lines = 0;
    bool intended_valid = true;
};

[[nodiscard]] GeneratedProgram
generate_program(std::uint64_t seed, const GeneratorSettings& settings);

[[nodiscard]] std::string join_lines(const std::vector<std::string>& lines);

}
