#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "build/module_summary.hpp"
#include "c/import/std_imports.hpp"
#include "check/check.hpp"
#include "contract.hpp"
#include "diagnostics.hpp"
#include "interner.hpp"
#include "package/resolve.hpp"
#include "project/deps/resolve.hpp"
#include "source_map.hpp"

namespace mosaic::driver {

inline constexpr int exit_ok = 0;
inline constexpr int exit_failure = 1;
inline constexpr int exit_usage = 2;

enum class DiagnosticFormat : std::uint8_t {
    Human,
    Json,
    Sarif,
};

struct Compilation {
    base::SourceMap sources;
    base::Diagnostics diagnostics;
    base::Interner interner;
    SourceSet set;
    sema::Resolved resolved;
    sema::Typed typed;
    std::string target;
    std::string sysroot;
    std::vector<std::string> contract_paths;
    std::vector<std::string> input_paths;
    c_contract::ContractSet contracts;
    int jobs = 0;
    ModuleContext summary_context;
    std::vector<ModuleSummary> module_summaries;
    std::vector<ModuleSummary> initial_summaries;
    std::vector<bool> initial_parse_clean;
    ModuleSummaryStats summary_stats;
};

std::vector<std::string> expand_paths(const std::vector<std::string>& paths);

std::optional<Project> current_project_or_report();

bool analyze(Compilation& compilation, const std::vector<std::string>& paths);

bool analyze_text(Compilation& compilation, std::string path, std::string text);

std::string analysis_summary_text(const Compilation& compilation);

int run_program(Compilation& compilation, bool trace, bool paranoid = false);

struct SourceOverride {
    std::string path;
    std::string text;
};

enum class ProjectStatus : std::uint8_t {
    NoProject,
    Checked,
    Failed,
};

struct ProjectCheck {
    ProjectStatus status = ProjectStatus::NoProject;
    std::string error;
};

ProjectCheck analyze_project(
    Compilation& compilation,
    const std::string& document_path,
    const std::vector<SourceOverride>& overrides
);

void check_ownership(Compilation& compilation);

void print_diagnostics(
    const Compilation& compilation,
    DiagnosticFormat format = DiagnosticFormat::Human
);

bool write_file(const std::string& path, const std::string& contents);

}
