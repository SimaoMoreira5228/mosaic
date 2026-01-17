#include "bench/report/baseline.hpp"

#include <charconv>
#include <cstddef>
#include <cstdint>
#include <format>
#include <optional>
#include <string>
#include <string_view>

namespace mosaic::bench {

namespace {

std::optional<std::string_view> value_after(std::string_view text, std::string_view key) {
    const std::string needle = std::format("\"{}\":", key);
    const std::size_t at = text.find(needle);
    if (at == std::string_view::npos) {
        return std::nullopt;
    }

    std::string_view rest = text.substr(at + needle.size());
    const std::size_t first = rest.find_first_not_of(' ');
    if (first == std::string_view::npos) {
        return std::nullopt;
    }
    return rest.substr(first);
}

std::optional<double> number_after(std::string_view text, std::string_view key) {
    const auto rest = value_after(text, key);
    if (!rest.has_value()) {
        return std::nullopt;
    }

    double number = 0.0;
    const auto [end, error] = std::from_chars(rest->data(), rest->data() + rest->size(), number);
    if (error != std::errc()) {
        return std::nullopt;
    }
    return number;
}

std::optional<std::string_view> text_after(std::string_view text, std::string_view key) {
    const auto rest = value_after(text, key);
    if (!rest.has_value() || rest->empty() || rest->front() != '"') {
        return std::nullopt;
    }

    const std::string_view body = rest->substr(1);
    const std::size_t close = body.find('"');
    if (close == std::string_view::npos) {
        return std::nullopt;
    }
    return body.substr(0, close);
}

}

std::optional<Baseline> parse_baseline(std::string_view text) {
    const auto lines = number_after(text, "corpus_lines");
    const std::size_t phases_at = text.find("\"phases\":");
    if (!lines.has_value() || phases_at == std::string_view::npos) {
        return std::nullopt;
    }

    Baseline baseline;
    baseline.corpus_lines = static_cast<std::uint64_t>(*lines);

    std::string_view rest = text.substr(phases_at);
    for (std::size_t open = rest.find('{'); open != std::string_view::npos; open = rest.find('{')) {
        rest = rest.substr(open + 1);

        const std::size_t close = rest.find('}');
        if (close == std::string_view::npos) {
            return std::nullopt;
        }

        const std::string_view object = rest.substr(0, close);
        const auto name = text_after(object, "name");
        if (!name.has_value()) {
            return std::nullopt;
        }

        baseline.phases.push_back(
            BaselinePhase{
                .name = std::string(*name),
                .instructions_per_line = number_after(object, "instructions_per_line"),
            }
        );
        rest = rest.substr(close + 1);
    }

    if (baseline.phases.empty()) {
        return std::nullopt;
    }
    return baseline;
}

CheckResult
check_against_baseline(const Baseline& baseline, const Report& report, double tolerance) {
    if (!report.counters) {
        return CheckResult{
            .status = CheckStatus::Unavailable,
            .message = "instruction counters are unavailable on this machine; "
                       "skipping the regression check\n",
        };
    }

    if (baseline.corpus_lines != report.lines) {
        return CheckResult{
            .status = CheckStatus::CorpusChanged,
            .message = std::format(
                "baseline was recorded for a {}-line corpus but this run has {} lines; "
                "regenerate it with --update\n",
                baseline.corpus_lines,
                report.lines
            ),
        };
    }

    CheckResult result;
    bool compared = false;

    for (const PhaseReport& phase : report.phases) {
        const auto current = phase.instructions_per_line();

        for (const BaselinePhase& recorded : baseline.phases) {
            if (recorded.name != phase.name || !recorded.instructions_per_line.has_value()) {
                continue;
            }
            if (!current.has_value() || *recorded.instructions_per_line <= 0.0) {
                continue;
            }

            compared = true;
            const double change =
                (*current - *recorded.instructions_per_line) / *recorded.instructions_per_line;
            const bool regressed = change > tolerance;

            result.message += std::format(
                "{:<8} {:>12.1f} -> {:>12.1f} instr/line {:>+7.2f}% {}\n",
                phase.name,
                *recorded.instructions_per_line,
                *current,
                change * 100.0,
                regressed ? "REGRESSION" : "ok"
            );
            if (regressed) {
                result.status = CheckStatus::Regressed;
            }
        }
    }

    if (!compared) {
        return CheckResult{
            .status = CheckStatus::Unavailable,
            .message = "baseline holds no instruction counts; regenerate it with --update\n",
        };
    }
    return result;
}

}
