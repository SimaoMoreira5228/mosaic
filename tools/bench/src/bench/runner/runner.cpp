#include "bench/runner/runner.hpp"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <format>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "bench/runner/phases.hpp"

namespace mosaic::bench {

namespace {

struct Sample {
    double seconds = 0.0;
    std::optional<std::uint64_t> instructions;
};

Sample measure(Phase& phase, const InstructionCounter& counter) {
    const auto begin = std::chrono::steady_clock::now();
    counter.start();
    phase.run();
    const std::optional<std::uint64_t> instructions = counter.stop();
    const auto end = std::chrono::steady_clock::now();

    return Sample{
        .seconds = std::chrono::duration<double>(end - begin).count(),
        .instructions = instructions,
    };
}

double median_seconds(std::vector<double> seconds) {
    std::ranges::sort(seconds);
    return seconds[seconds.size() / 2];
}

std::expected<PhaseReport, std::string> run_phase(
    Phase& phase,
    const Corpus& corpus,
    const RunConfig& config,
    const InstructionCounter& counter
) {
    for (std::size_t i = 0; i < config.warmup; ++i) {
        phase.run();
        phase.release();
    }

    std::vector<double> seconds;
    std::optional<std::uint64_t> least;
    std::uint64_t digest = 0;

    for (std::size_t i = 0; i < config.repetitions; ++i) {
        const Sample sample = measure(phase, counter);

        if (phase.errors() != 0) {
            return std::unexpected(
                std::format(
                    "phase {} reported {} errors on the corpus",
                    phase.name(),
                    phase.errors()
                )
            );
        }

        digest = phase.digest();
        phase.release();

        seconds.push_back(sample.seconds);
        if (sample.instructions.has_value() &&
            (!least.has_value() || *sample.instructions < *least)) {
            least = sample.instructions;
        }
    }

    return PhaseReport{
        .name = std::string(phase.name()),
        .lines = corpus.lines,
        .bytes = corpus.bytes,
        .seconds = seconds.empty() ? 0.0 : median_seconds(seconds),
        .instructions = least,
        .digest = digest,
    };
}

}

std::expected<Report, std::string> run_benchmark(
    Staged& staged,
    const Corpus& corpus,
    const RunConfig& config,
    const InstructionCounter& counter
) {
    Report report{
        .files = corpus.files.size(),
        .lines = corpus.lines,
        .bytes = corpus.bytes,
        .examples = corpus.examples,
        .repetitions = config.repetitions,
        .counters = counter.available(),
        .phases = {},
    };

    for (const auto& phase : make_phases(staged)) {
        auto result = run_phase(*phase, corpus, config, counter);
        if (!result) {
            return std::unexpected(result.error());
        }
        report.phases.push_back(*std::move(result));
    }
    return report;
}

}
