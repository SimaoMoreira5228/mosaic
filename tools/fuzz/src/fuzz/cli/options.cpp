#include "fuzz/cli/options.hpp"

#include <charconv>

namespace mosaic::fuzz {

namespace {

constexpr unsigned max_jobs = 4;

bool parse_number(std::string_view text, std::uint64_t& value) {
    const auto parsed = std::from_chars(text.data(), text.data() + text.size(), value);
    return parsed.ec == std::errc{} && parsed.ptr == text.data() + text.size();
}

}

std::expected<Options, std::string> parse_options(std::span<const std::string_view> arguments) {
    Options options;

    for (std::size_t i = 0; i < arguments.size(); ++i) {
        const std::string_view argument = arguments[i];
        if (argument == "--help") {
            options.help = true;
            continue;
        }
        if (argument == "--print") {
            options.print_only = true;
            continue;
        }
        if (argument == "--no-minimize") {
            options.minimize = false;
            continue;
        }
        if (argument == "--verbose") {
            options.verbose = true;
            continue;
        }

        if (i + 1 >= arguments.size()) {
            return std::unexpected("option " + std::string(argument) + " needs a value");
        }

        const std::string_view value = arguments[++i];
        std::uint64_t number = 0;
        const bool numeric = argument == "--seed" || argument == "--count" ||
            argument == "--jobs" || argument == "--c-every" || argument == "--max-findings";
        if (numeric && !parse_number(value, number)) {
            return std::unexpected("option " + std::string(argument) + " needs a number");
        }

        if (argument == "--evaluate") {
            options.evaluate_path = std::string(value);
        } else if (argument == "--mosaic") {
            options.mosaic = std::string(value);
        } else if (argument == "--cc") {
            options.cc = std::string(value);
        } else if (argument == "--work") {
            options.work_directory = std::string(value);
        } else if (argument == "--corpus") {
            options.corpus_directory = std::string(value);
        } else if (argument == "--seed") {
            options.seed = number;
        } else if (argument == "--count") {
            options.count = number;
        } else if (argument == "--jobs") {
            options.jobs = static_cast<unsigned>(std::min<std::uint64_t>(number, max_jobs));
        } else if (argument == "--c-every") {
            options.c_every = number;
        } else if (argument == "--max-findings") {
            options.max_findings_per_class = number;
        } else {
            return std::unexpected("unknown option " + std::string(argument));
        }
    }

    if (!options.help && !options.print_only &&
        (options.mosaic.empty() || options.work_directory.empty())) {
        return std::unexpected("--mosaic and --work are required");
    }
    return options;
}

std::string_view usage_text() {
    return "usage: mosaic_fuzz --mosaic <path> --work <dir> [--corpus <dir>] [--seed <n>]\n"
           "                   [--count <n>] [--jobs <n, at most 4>] [--c-every <n, 0 disables>]\n"
           "                   [--cc <compiler>] [--max-findings <n>] [--no-minimize] [--verbose]\n"
           "       mosaic_fuzz --print --seed <n>\n";
}

}
