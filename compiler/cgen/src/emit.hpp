#pragma once

#include <cstdint>
#include <expected>
#include <string>
#include <vector>

#include "ir/body.hpp"
#include "ir/env.hpp"
#include "source_map.hpp"

namespace mosaic::cgen {

enum class CProfile : std::uint8_t {
    Portable,
    Extensions,
};

struct TypeLayout {
    std::string module;
    std::string type;
    std::string hash;
    bool reloadable = false;
};

struct Options {
    bool library = false;
    std::vector<std::string> includes;
    std::string accessor_decls;
    std::string accessors;
    std::vector<TypeLayout> layouts;
    CProfile profile = CProfile::Portable;
};

struct ModuleC {
    std::string path;
    std::string module;
    std::string text;
};

struct SplitC {
    std::string header;
    std::string shared;
    std::vector<ModuleC> modules;
    std::vector<ModuleC> functions;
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

[[nodiscard]] std::expected<void, Error> emit_test_c_modules(
    const mir::Mir& mir,
    const mir::Env& env,
    const base::SourceMap& sources,
    const Options& options,
    SplitC& out
);

}
