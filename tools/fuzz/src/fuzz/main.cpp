#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string_view>
#include <vector>

#include "fuzz/campaign/campaign.hpp"
#include "fuzz/cli/options.hpp"
#include "fuzz/gen/program.hpp"
#include "fuzz/oracle/oracle.hpp"

namespace {

constexpr int exit_clean = 0;
constexpr int exit_findings = 1;
constexpr int exit_usage = 2;

void print_counts(const char* title, const std::map<std::string, std::uint64_t>& counts) {
    std::cout << title << '\n';
    if (counts.empty()) {
        std::cout << "  none\n";
    }
    for (const auto& [name, count] : counts) {
        std::cout << "  " << name << ": " << count << '\n';
    }
}

int evaluate_file(const mosaic::fuzz::Options& options) {
    std::ifstream stream(options.evaluate_path, std::ios::binary);
    if (!stream) {
        std::cerr << "error: cannot read " << options.evaluate_path << '\n';
        return exit_usage;
    }

    std::ostringstream text;
    text << stream.rdbuf();

    mosaic::fuzz::OracleConfig config;
    config.mosaic = options.mosaic;
    config.cc = options.cc;
    config.work_directory = options.work_directory;
    config.run_c = options.c_every != 0;
    std::filesystem::create_directories(config.work_directory);

    const mosaic::fuzz::Evaluation evaluation =
        mosaic::fuzz::evaluate_program(config, text.str(), "evaluate");
    std::cout << "finding: " << mosaic::fuzz::finding_name(evaluation.finding) << '\n';
    if (!evaluation.detail.empty()) {
        std::cout << "detail: " << evaluation.detail << '\n';
    }
    return exit_clean;
}

void print_report(const mosaic::fuzz::CampaignReport& report) {
    const double rate = report.programs == 0
        ? 0.0
        : 100.0 * static_cast<double>(report.accepted) / static_cast<double>(report.programs);

    std::cout << "programs: " << report.programs << '\n';
    std::cout << "accepted: " << report.accepted << " (" << rate << "%)\n";
    std::cout << "intended valid: " << report.intended_valid
              << ", rejected anyway: " << report.intended_valid_rejected << '\n';
    std::cout << "misusing programs accepted: " << report.misuse_accepted << '\n';
    std::cout << "ran through C: " << report.c_runs << '\n';
    print_counts("rejected by code:", report.rejected_by_code);
    print_counts("false positives by code:", report.false_positive_by_code);
    print_counts("findings:", report.findings);
    for (const std::string& path : report.saved) {
        std::cout << "saved " << path << '\n';
    }
}

}

int main(int argc, char** argv) {
    std::vector<std::string_view> arguments(argv + 1, argv + argc);
    const auto options = mosaic::fuzz::parse_options(arguments);
    if (!options) {
        std::cerr << "error: " << options.error() << '\n' << mosaic::fuzz::usage_text();
        return exit_usage;
    }

    if (options->help) {
        std::cout << mosaic::fuzz::usage_text();
        return exit_clean;
    }

    if (options->print_only) {
        const auto program =
            mosaic::fuzz::generate_program(options->seed, mosaic::fuzz::GeneratorSettings{});
        std::cout << mosaic::fuzz::join_lines(program.lines);
        return exit_clean;
    }

    if (!options->evaluate_path.empty()) {
        return evaluate_file(*options);
    }

    mosaic::fuzz::Campaign campaign(*options);
    const mosaic::fuzz::CampaignReport report = campaign.run();
    print_report(report);
    return report.findings.empty() ? exit_clean : exit_findings;
}
