#include "bench/cli/options.hpp"

#include <charconv>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <string_view>
#include <system_error>

namespace mosaic::bench {

namespace {

template <typename Number> std::optional<Number> parse_number(std::string_view text) {
    Number number{};
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), number);
    if (error != std::errc() || end != text.data() + text.size()) {
        return std::nullopt;
    }
    return number;
}

std::optional<double> parse_tolerance(std::string_view text) {
    const bool percent = text.ends_with('%');
    if (percent) {
        text.remove_suffix(1);
    }

    const auto number = parse_number<double>(text);
    if (!number.has_value() || *number < 0.0) {
        return std::nullopt;
    }
    return percent ? *number / 100.0 : *number;
}

}

std::expected<Options, std::string> parse_options(std::span<const std::string_view> arguments) {
    Options options;

    for (std::size_t i = 0; i < arguments.size(); ++i) {
        const std::string_view flag = arguments[i];

        if (flag == "--help" || flag == "-h") {
            options.help = true;
            continue;
        }

        if (flag == "--package") {
            options.package = true;
            continue;
        }

        if (i + 1 >= arguments.size()) {
            return std::unexpected("missing value for " + std::string(flag));
        }

        const std::string_view value = arguments[++i];
        if (flag == "--programs") {
            options.program_directories.emplace_back(value);
        } else if (flag == "--json") {
            options.json_path = std::string(value);
        } else if (flag == "--check") {
            options.check_path = std::string(value);
        } else if (flag == "--update") {
            options.update_path = std::string(value);
        } else if (flag == "--tolerance") {
            const auto tolerance = parse_tolerance(value);
            if (!tolerance.has_value()) {
                return std::unexpected("invalid tolerance: " + std::string(value));
            }
            options.tolerance = *tolerance;
        } else if (flag == "--reps") {
            const auto count = parse_number<std::size_t>(value);
            if (!count.has_value() || *count == 0) {
                return std::unexpected("invalid repetition count: " + std::string(value));
            }
            options.run.repetitions = *count;
        } else if (flag == "--warmup") {
            const auto count = parse_number<std::size_t>(value);
            if (!count.has_value()) {
                return std::unexpected("invalid warmup count: " + std::string(value));
            }
            options.run.warmup = *count;
        } else if (flag == "--lines") {
            const auto count = parse_number<std::size_t>(value);
            if (!count.has_value() || *count == 0) {
                return std::unexpected("invalid line count: " + std::string(value));
            }
            options.synthetic_lines = *count;
        } else if (flag == "--repeat") {
            const auto count = parse_number<std::size_t>(value);
            if (!count.has_value()) {
                return std::unexpected("invalid example repeat count: " + std::string(value));
            }
            options.example_repeats = *count;
        } else if (flag == "--seed") {
            const auto seed = parse_number<std::uint64_t>(value);
            if (!seed.has_value()) {
                return std::unexpected("invalid seed: " + std::string(value));
            }
            options.seed = *seed;
        } else {
            return std::unexpected("unknown option: " + std::string(flag));
        }
    }
    return options;
}

std::string_view usage_text() {
    return "usage: mosaic_bench [options]\n"
           "  --json FILE        write the full report as JSON\n"
           "  --update FILE      record instructions per line as the baseline\n"
           "  --check FILE       exit 1 if any phase regresses against the baseline\n"
           "  --tolerance PCT    allowed regression, default 2%\n"
           "  --reps N           measured repetitions per phase, default 5\n"
           "  --warmup N         unmeasured warmup runs per phase, default 1\n"
           "  --lines N          synthetic corpus size in lines, default 100000\n"
           "  --repeat N         copies of the example programs, default 40\n"
           "  --package          measure std alone instead of the synthetic corpus\n"
           "  --programs DIR     with --package, add the programs in DIR (repeatable)\n"
           "  --seed N           corpus seed\n";
}

}
