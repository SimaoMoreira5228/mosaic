#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "build/type_hash.hpp"
#include "c/import/std_imports.hpp"
#include "emit.hpp"

namespace mosaic::driver {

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
};

std::optional<GeneratedC> generate_c(
    const std::vector<std::string>& paths,
    bool library,
    std::string_view target = {},
    std::string_view sysroot = {},
    bool debug = false,
    cgen::CProfile profile = cgen::CProfile::Portable
);

std::optional<GeneratedSplit> generate_c_modules(
    const std::vector<std::string>& paths,
    bool library,
    std::string_view target = {},
    std::string_view sysroot = {},
    bool tests = false,
    bool debug = false,
    cgen::CProfile profile = cgen::CProfile::Portable
);

std::string module_file_name(std::string_view path);

int emit_c_command(const CArguments& arguments);

int emit_header_command(const CArguments& arguments);

int build_command(const CArguments& arguments);

}
