#pragma once

#include <string>
#include <string_view>
#include <vector>

#include "c/backend/c_backend.hpp"
#include "run/pipeline.hpp"

namespace mosaic::driver {

struct MirMode {
    bool emit = false;
    bool verify = false;
    bool ownership = false;
    bool bce_report = false;
    bool trust_report = false;
    std::vector<std::string> contracts = {};
};

int usage();

int lex_command(const std::string& path);
int parse_command(const std::string& path);

struct CheckReport {
    int status = exit_failure;
    std::string json;
};

int check_command(
    const std::vector<std::string>& paths,
    MirMode mode,
    DiagnosticFormat format,
    std::string_view target,
    std::string_view sysroot,
    int jobs = 0
);

[[nodiscard]] CheckReport check_report(
    const std::vector<std::string>& paths,
    MirMode mode,
    std::string_view target,
    std::string_view sysroot,
    int jobs = 0
);

int check_watch_command(
    const std::vector<std::string>& initial_paths,
    MirMode mode,
    DiagnosticFormat format,
    std::string_view target,
    std::string_view sysroot,
    int interval_ms,
    int jobs = 0
);

int run_command(
    const std::vector<std::string>& paths,
    bool trace,
    bool paranoid,
    std::string_view target,
    std::string_view sysroot,
    int jobs = 0
);

int fmt_command(const std::vector<std::string>& arguments);

int expand_command(
    const std::string& type_name,
    const std::vector<std::string>& paths,
    std::string_view target,
    std::string_view sysroot
);

int demangle_command(std::string_view symbol);

CArguments parse_c_arguments(int argc, char** argv);

std::vector<std::string> project_paths();

}
