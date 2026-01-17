#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "bench/report/report.hpp"

namespace mosaic::bench {

struct BaselinePhase {
    std::string name;
    std::optional<double> instructions_per_line;
};

struct Baseline {
    std::uint64_t corpus_lines = 0;
    std::vector<BaselinePhase> phases;
};

enum class CheckStatus : std::uint8_t {
    Passed,
    Regressed,
    Unavailable,
    CorpusChanged,
};

struct CheckResult {
    CheckStatus status = CheckStatus::Passed;
    std::string message;
};

[[nodiscard]] std::optional<Baseline> parse_baseline(std::string_view text);

[[nodiscard]] CheckResult
check_against_baseline(const Baseline& baseline, const Report& report, double tolerance);

}
