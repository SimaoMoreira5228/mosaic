#pragma once

#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace mosaic::c_import {

struct InterpWrapper {
    std::string module;
    std::string name;
    std::string symbol;
    std::string code;
};

struct Generated {
    std::string module;
    std::string accessor_decls;
    std::string accessor_defs;
    std::vector<InterpWrapper> interp_wrappers;
    std::vector<std::string> limitations;
};

std::optional<Generated> generate(
    std::string_view header,
    std::string_view module,
    std::span<const std::string> include_dirs,
    std::span<const std::string> defines,
    std::string_view standard,
    std::string_view target,
    std::string_view sysroot,
    std::string_view resource_dir,
    std::string_view strip_prefix,
    std::string& error
);

}
