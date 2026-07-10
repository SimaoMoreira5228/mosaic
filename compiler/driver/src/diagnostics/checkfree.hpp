#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "diagnostics.hpp"
#include "ids.hpp"
#include "ir/body.hpp"
#include "ir/env.hpp"
#include "source_map.hpp"

namespace mosaic::driver {

struct CheckSite {
    std::string function;
    base::FileId file;
    sema::DefId def;
    base::Span span;
    std::string kind;
};

[[nodiscard]] std::uint32_t remaining_check_count(const mir::Body& body);

[[nodiscard]] std::vector<CheckSite> remaining_checks(const mir::Mir& mir, const mir::Env& env);

void report_remaining_checks(
    const mir::Mir& mir,
    const mir::Env& env,
    const base::SourceMap& sources
);

void enforce_checkfree(const mir::Mir& mir, const mir::Env& env, base::Diagnostics& diagnostics);

}
