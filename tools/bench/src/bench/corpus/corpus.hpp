#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <vector>

#include "bench/corpus/source.hpp"

namespace mosaic::bench {

struct CorpusConfig {
    std::uint64_t seed = 0x4D6F7361696355ULL;
    std::size_t synthetic_lines = 100000;
    std::size_t module_lines = 400;
    std::size_t example_repeats = 40;
    std::vector<std::filesystem::path> example_directories;
    std::vector<std::filesystem::path> program_directories;
    bool include_std = false;
};

struct Corpus {
    std::vector<SourceText> files;
    std::size_t lines = 0;
    std::size_t bytes = 0;
    std::size_t examples = 0;
    std::size_t packaged = 0;
};

[[nodiscard]] Corpus build_corpus(const CorpusConfig& config);

}
