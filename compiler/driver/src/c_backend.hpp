#pragma once

#include <optional>
#include <string>
#include <vector>

#include "std_imports.hpp"

namespace mosaic::driver {

struct CArguments {
    std::string output;
    std::string compiler;
    std::vector<std::string> flags;
    std::vector<std::string> paths;
    bool via_c = false;
    bool library = false;
    bool valid = true;
};

struct GeneratedC {
    std::string text;
    std::vector<std::string> include_dirs;
    std::vector<std::string> defines;
    std::string standard;
    std::vector<CImportUnit> units;
};

std::optional<GeneratedC> generate_c(const std::vector<std::string>& paths, bool library);

int emit_c_command(const CArguments& arguments);

int emit_header_command(const CArguments& arguments);

int build_command(const CArguments& arguments);

}
