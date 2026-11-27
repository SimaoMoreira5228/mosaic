#include "fuzz/campaign/campaign.hpp"

#include <filesystem>
#include <iostream>
#include <thread>

#include "fuzz/corpus/corpus.hpp"
#include "fuzz/gen/program.hpp"
#include "fuzz/minimize/minimize.hpp"

namespace mosaic::fuzz {

namespace {

OracleConfig config_for(const Options& options, bool run_c) {
    OracleConfig config;
    config.mosaic = options.mosaic;
    config.cc = options.cc;
    config.work_directory = options.work_directory;
    config.run_c = run_c;
    return config;
}

bool needs_c(Finding finding) {
    return finding == Finding::CCompileError || finding == Finding::CSanitizer ||
        finding == Finding::CCrash || finding == Finding::OutputMismatch;
}

}

CampaignReport Campaign::run() {
    std::filesystem::create_directories(options_.work_directory);
    next_seed_ = options_.seed;

    std::vector<std::thread> threads;
    for (unsigned worker = 0; worker < options_.jobs; ++worker) {
        threads.emplace_back([this, worker] {
            work(worker);
        });
    }
    for (std::thread& thread : threads) {
        thread.join();
    }
    return report_;
}

void Campaign::work(unsigned worker) {
    const std::uint64_t last = options_.seed + options_.count;

    while (true) {
        std::uint64_t seed = 0;
        {
            const std::lock_guard<std::mutex> guard(mutex_);
            if (next_seed_ >= last) {
                return;
            }
            seed = next_seed_++;
        }
        process_seed(worker, seed);
    }
}

void Campaign::process_seed(unsigned worker, std::uint64_t seed) {
    const GeneratedProgram program = generate_program(seed, GeneratorSettings{});
    const bool run_c = options_.c_every != 0 && seed % options_.c_every == 0;
    const OracleConfig config = config_for(options_, run_c);
    const std::string slot = "w" + std::to_string(worker);

    const Evaluation evaluation = evaluate_program(config, join_lines(program.lines), slot);

    {
        const std::lock_guard<std::mutex> guard(mutex_);
        ++report_.programs;
        report_.intended_valid += program.intended_valid ? 1 : 0;
        report_.accepted += evaluation.accepted ? 1 : 0;
        report_.c_runs += run_c && evaluation.accepted ? 1 : 0;

        if (evaluation.finding == Finding::Rejected) {
            ++report_.rejected_by_code[evaluation.diagnostic_code];
            if (program.intended_valid) {
                ++report_.intended_valid_rejected;
                ++report_.false_positive_by_code[evaluation.diagnostic_code];
                if (options_.verbose) {
                    std::cerr << "false-positive seed " << seed << ' ' << evaluation.diagnostic_code
                              << '\n';
                }
            }
        } else if (evaluation.accepted && !program.intended_valid) {
            ++report_.misuse_accepted;
            if (options_.verbose) {
                std::cerr << "misuse-accepted seed " << seed << '\n';
            }
        }

        if (is_soundness_finding(evaluation.finding)) {
            if (options_.verbose) {
                std::cerr << "finding seed " << seed << ' ' << finding_name(evaluation.finding)
                          << ": " << evaluation.detail << '\n';
            }
            ++report_.findings[std::string(finding_name(evaluation.finding))];
        }
    }

    if (is_soundness_finding(evaluation.finding)) {
        handle_finding(
            worker,
            seed,
            config,
            program.lines,
            program.prelude_lines,
            evaluation.finding
        );
    }
}

void Campaign::handle_finding(
    unsigned worker,
    std::uint64_t seed,
    const OracleConfig& config,
    const std::vector<std::string>& lines,
    std::size_t prelude_lines,
    Finding finding
) {
    {
        const std::lock_guard<std::mutex> guard(mutex_);
        if (saved_per_class_[finding] >= options_.max_findings_per_class) {
            return;
        }
        ++saved_per_class_[finding];
    }

    std::vector<std::string> reduced = lines;
    if (options_.minimize) {
        OracleConfig probe = config;
        probe.run_c = needs_c(finding);
        const std::string slot = "m" + std::to_string(worker);

        const StillFails still_fails = [&](const std::vector<std::string>& candidate) {
            const Evaluation again = evaluate_program(probe, join_lines(candidate), slot);
            return again.finding == finding;
        };
        reduced = minimize_lines(lines, prelude_lines, still_fails, MinimizeBudget{});
    }

    if (options_.corpus_directory.empty()) {
        return;
    }

    const SavedFinding saved =
        save_finding(options_.corpus_directory, options_.mosaic, finding, seed, reduced);
    const std::lock_guard<std::mutex> guard(mutex_);
    report_.saved.push_back(saved.path);
}

}
