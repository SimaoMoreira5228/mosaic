#pragma once

#include <expected>
#include <string>
#include <vector>

#include "ir/body.hpp"
#include "ir/env.hpp"
#include "source_map.hpp"

namespace mosaic::cgen {

struct Options {
    bool library = false;
    std::vector<std::string> includes;
};

struct ModuleC {
    std::string path;
    std::string text;
};

struct SplitC {
    std::string header;
    std::string shared;
    std::vector<ModuleC> modules;
    std::string exports;
};

struct Error {
    std::string code;
    std::string message;
};

[[nodiscard]] std::expected<void, Error> emit_c(
    const mir::Mir& mir,
    const mir::Env& env,
    const base::SourceMap& sources,
    const Options& options,
    std::string& out
);

[[nodiscard]] std::expected<void, Error> emit_c_modules(
    const mir::Mir& mir,
    const mir::Env& env,
    const base::SourceMap& sources,
    const Options& options,
    SplitC& out
);

}
