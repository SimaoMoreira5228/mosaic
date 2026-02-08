#pragma once

#include <optional>
#include <string>
#include <vector>

#include "check/check.hpp"
#include "diagnostics.hpp"
#include "interner.hpp"
#include "package/resolve.hpp"
#include "project/resolve.hpp"
#include "source_map.hpp"
#include "std_imports.hpp"

namespace mosaic::driver {

inline constexpr int exit_ok = 0;
inline constexpr int exit_failure = 1;
inline constexpr int exit_usage = 2;

struct Compilation {
    base::SourceMap sources;
    base::Diagnostics diagnostics;
    base::Interner interner;
    SourceSet set;
    sema::Resolved resolved;
    sema::Typed typed;
};

std::vector<std::string> expand_paths(const std::vector<std::string>& paths);

std::optional<Project> current_project_or_report();

bool analyze(Compilation& compilation, const std::vector<std::string>& paths);

void print_diagnostics(const Compilation& compilation);

bool write_file(const std::string& path, const std::string& contents);

}
