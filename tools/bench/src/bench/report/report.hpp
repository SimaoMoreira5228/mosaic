#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace mosaic::bench {

struct PhaseReport {
    std::string name;
    std::uint64_t lines = 0;
    std::uint64_t bytes = 0;
    double seconds = 0.0;
    std::optional<std::uint64_t> instructions;
    std::uint64_t digest = 0;

    [[nodiscard]] double lines_per_second() const {
        return seconds > 0.0 ? static_cast<double>(lines) / seconds : 0.0;
    }

    [[nodiscard]] double bytes_per_second() const {
        return seconds > 0.0 ? static_cast<double>(bytes) / seconds : 0.0;
    }

    [[nodiscard]] std::optional<double> instructions_per_line() const {
        if (!instructions.has_value() || lines == 0) {
            return std::nullopt;
        }
        return static_cast<double>(*instructions) / static_cast<double>(lines);
    }
};

struct Report {
    std::size_t files = 0;
    std::uint64_t lines = 0;
    std::uint64_t bytes = 0;
    std::size_t examples = 0;
    std::size_t repetitions = 0;
    bool counters = false;
    std::vector<PhaseReport> phases;
};

}
