#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "build/module_summary.hpp"

namespace mosaic::meta {
struct MetaDependency;
}

namespace mosaic::driver {

struct Compilation;

[[nodiscard]] std::string generator_environment_hash(const Compilation& compilation);

void restore_cached_expansions(
    Compilation& compilation,
    std::string_view environment_hash,
    std::vector<std::uint8_t>& preexpanded
);

[[nodiscard]] std::vector<MetaCacheInput>
collect_meta_inputs(const Compilation& compilation, const mosaic::meta::MetaDependency& dependency);

void refresh_and_save_summaries(
    Compilation& compilation,
    std::span<const std::vector<std::string>> meta_dependencies,
    std::span<const std::vector<MetaCacheInput>> meta_inputs,
    std::span<const std::uint8_t> meta_modified,
    std::span<const std::uint8_t> preexpanded,
    const std::string& meta_environment_hash,
    bool meta_ran
);

}
