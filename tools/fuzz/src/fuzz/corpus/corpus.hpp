#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "fuzz/oracle/oracle.hpp"

namespace mosaic::fuzz {

struct SavedFinding {
    Finding finding = Finding::None;
    std::string path;
};

[[nodiscard]] SavedFinding save_finding(
    const std::string& corpus_directory,
    const std::string& mosaic,
    Finding finding,
    std::uint64_t seed,
    const std::vector<std::string>& lines
);

}
