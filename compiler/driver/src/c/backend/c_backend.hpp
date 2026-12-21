#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "build/cache.hpp"
#include "build/type_hash.hpp"
#include "c/import/std_imports.hpp"
#include "emit.hpp"

namespace mosaic::driver {

enum class CUnitMode : std::uint8_t {
    Function,
    Batch,
    Whole,
};

struct CArguments {
    std::string output;
    std::string compiler;
    std::string target;
    std::string sysroot;
    std::string split;
    std::vector<std::string> flags;
    std::vector<std::string> paths;
    bool via_c = false;
    bool library = false;
    bool shared = false;
    bool tests = false;
    bool run_output = true;
    bool timings = false;
    bool debug = false;
    int jobs = 0;
    int c_batch_size = 16;
    CUnitMode c_units = CUnitMode::Batch;
    bool c_units_set = false;
    bool valid = true;
    cgen::CProfile profile = cgen::CProfile::Portable;
};

struct GeneratedC {
    std::string text;
    std::vector<std::string> include_dirs;
    std::vector<std::string> defines;
    std::string standard;
    std::vector<CImportUnit> units;
    std::vector<TypeLayoutHash> layouts;
    std::vector<std::string> contracts;
};

struct GeneratedSplit {
    cgen::SplitC split;
    std::vector<std::string> include_dirs;
    std::vector<std::string> defines;
    std::string standard;
    std::vector<std::string> includes;
    std::vector<CImportUnit> units;
    std::vector<TypeLayoutHash> layouts;
    std::vector<std::string> contracts;
    std::vector<ModuleCacheKey> module_keys;
    std::size_t modules_reused = 0;
    std::size_t modules_rebuilt = 0;
    std::size_t functions_reused = 0;
    std::size_t functions_rebuilt = 0;
    std::size_t summary_cached = 0;
    std::size_t summary_parsed = 0;
    std::size_t summary_saved = 0;
    std::size_t summary_corrupt = 0;
    std::size_t meta_reused = 0;
    bool generated_cache_hit = false;
};

std::optional<GeneratedC> generate_c(
    const std::vector<std::string>& paths,
    bool library,
    std::string_view target = {},
    std::string_view sysroot = {},
    bool debug = false,
    cgen::CProfile profile = cgen::CProfile::Portable,
    int jobs = 1
);

std::optional<GeneratedSplit> generate_c_modules(
    const std::vector<std::string>& paths,
    bool library,
    std::string_view target = {},
    std::string_view sysroot = {},
    bool tests = false,
    bool debug = false,
    cgen::CProfile profile = cgen::CProfile::Portable,
    int jobs = 1
);

std::string module_file_name(std::string_view path);

int emit_c_command(const CArguments& arguments);

int emit_header_command(const CArguments& arguments);

int build_command(const CArguments& arguments);

}
