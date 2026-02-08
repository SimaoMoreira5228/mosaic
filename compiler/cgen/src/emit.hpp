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

}
