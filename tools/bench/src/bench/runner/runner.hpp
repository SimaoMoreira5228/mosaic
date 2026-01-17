#pragma once

#include <cstddef>
#include <expected>
#include <string>

#include "bench/corpus/corpus.hpp"
#include "bench/counters/counters.hpp"
#include "bench/report/report.hpp"
#include "bench/runner/staged.hpp"

namespace mosaic::bench {

struct RunConfig {
    std::size_t warmup = 1;
    std::size_t repetitions = 5;
};

[[nodiscard]] std::expected<Report, std::string> run_benchmark(
    Staged& staged,
    const Corpus& corpus,
    const RunConfig& config,
    const InstructionCounter& counter
);

}
