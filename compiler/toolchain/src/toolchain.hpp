#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace mosaic::toolchain {

struct ToolchainInfo {
    std::string version;
    std::string id;
    std::string resource_dir;
};

struct CompileResult {
    bool ok = false;
    std::string diagnostics;
};

struct DependencyResult {
    bool ok = false;
    std::string diagnostics;
    std::vector<std::string> files;
};

struct LinkResult {
    bool ok = false;
    std::string diagnostics;
};

struct LinkRequest {
    std::string output;
    std::vector<std::string> objects;
    std::vector<std::string> flags;
    std::string target;
    std::string sysroot;
};

[[nodiscard]] const ToolchainInfo& info();

[[nodiscard]] CompileResult compile(const std::vector<std::string>& arguments);
[[nodiscard]] CompileResult compile_pch(
    const std::string& header,
    const std::string& output,
    const std::string& standard,
    const std::vector<std::string>& flags
);
[[nodiscard]] DependencyResult dependencies(const std::vector<std::string>& arguments);
[[nodiscard]] LinkResult link(const LinkRequest& request);

[[nodiscard]] bool diagnostic_is_error(std::string_view diagnostics);

}
