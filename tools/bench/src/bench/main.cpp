#include <cstddef>
#include <fstream>
#include <iostream>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "bench/cli/options.hpp"
#include "bench/corpus/corpus.hpp"
#include "bench/counters/counters.hpp"
#include "bench/report/baseline.hpp"
#include "bench/report/json.hpp"
#include "bench/report/table.hpp"
#include "bench/runner/runner.hpp"
#include "bench/runner/staged.hpp"
#include "bench/runner/stats.hpp"

namespace {

constexpr int exit_ok = 0;
constexpr int exit_regression = 1;
constexpr int exit_error = 2;

bool write_file(const std::string& path, const std::string& contents) {
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    if (!stream) {
        return false;
    }

    stream << contents;
    return stream.good();
}

bool write_optional(const std::optional<std::string>& path, const std::string& contents) {
    if (!path.has_value()) {
        return true;
    }
    if (write_file(*path, contents)) {
        return true;
    }

    std::cerr << "error: cannot write " << *path << '\n';
    return false;
}

bool read_file(const std::string& path, std::string& contents) {
    std::ifstream stream(path, std::ios::binary);
    if (!stream) {
        return false;
    }

    contents.assign(std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>());
    return true;
}

mosaic::bench::CorpusConfig corpus_config(const mosaic::bench::Options& options) {
    mosaic::bench::CorpusConfig config;
    config.seed = options.seed;
    if (options.package) {
        config.synthetic_lines = 0;
        config.example_repeats = 0;
        config.include_std = true;
        config.program_directories.assign(
            options.program_directories.begin(),
            options.program_directories.end()
        );
        return config;
    }

    config.synthetic_lines = options.synthetic_lines;
    config.example_repeats = options.example_repeats;
    config.example_directories = {
        MOSAIC_BENCH_FRONT_GOLDEN_DIR,
        MOSAIC_BENCH_SEMA_GOLDEN_DIR,
    };
    return config;
}

int check_report(const std::string& path, double tolerance, const mosaic::bench::Report& report) {
    std::string text;
    if (!read_file(path, text)) {
        std::cerr << "error: cannot read baseline " << path
                  << "; create it with ./dev bench --update\n";
        return exit_error;
    }

    const auto baseline = mosaic::bench::parse_baseline(text);
    if (!baseline.has_value()) {
        std::cerr << "error: " << path << " is not a benchmark baseline\n";
        return exit_error;
    }

    const auto result = mosaic::bench::check_against_baseline(*baseline, report, tolerance);
    std::cout << result.message;

    switch (result.status) {
    case mosaic::bench::CheckStatus::Regressed:
        std::cout << "instruction regression above tolerance\n";
        return exit_regression;
    case mosaic::bench::CheckStatus::CorpusChanged:
        return exit_error;
    case mosaic::bench::CheckStatus::Passed:
    case mosaic::bench::CheckStatus::Unavailable:
        return exit_ok;
    }
    return exit_ok;
}

int run(const mosaic::bench::Options& options) {
    const mosaic::bench::InstructionCounter counter;

    if (options.check_path.has_value() && !counter.available()) {
        std::cout << "instruction counters are unavailable on this machine; "
                     "skipping the regression check\n";
        return exit_ok;
    }

    const mosaic::bench::Corpus corpus = mosaic::bench::build_corpus(corpus_config(options));

    auto staged = mosaic::bench::stage(corpus);
    if (!staged) {
        std::cerr << "error: " << staged.error() << '\n';
        return exit_error;
    }

    auto report = mosaic::bench::run_benchmark(**staged, corpus, options.run, counter);
    if (!report) {
        std::cerr << "error: " << report.error() << '\n';
        return exit_error;
    }

    std::cout << mosaic::bench::render_table(*report);
    std::cout << mosaic::bench::render_mir_stats(mosaic::bench::collect_mir_stats((*staged)->mir));

    const std::string json = mosaic::bench::render_json(*report);
    if (!write_optional(options.json_path, json) || !write_optional(options.update_path, json)) {
        return exit_error;
    }

    if (options.update_path.has_value() && !report->counters) {
        std::cerr << "warning: counters unavailable, the baseline holds no instruction counts\n";
    }

    if (options.check_path.has_value()) {
        return check_report(*options.check_path, options.tolerance, *report);
    }
    return exit_ok;
}

}

int main(int argc, char** argv) {
    const std::vector<std::string_view> arguments(argv + 1, argv + argc);

    const auto options = mosaic::bench::parse_options(arguments);
    if (!options) {
        std::cerr << "error: " << options.error() << '\n' << mosaic::bench::usage_text();
        return exit_error;
    }

    if (options->help) {
        std::cout << mosaic::bench::usage_text();
        return exit_ok;
    }
    return run(*options);
}
