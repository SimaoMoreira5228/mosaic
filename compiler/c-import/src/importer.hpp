#pragma once

#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace mosaic::c_import {

struct Generated {
    std::string module;
    std::string accessor_decls;
    std::string accessor_defs;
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
    std::string_view strip_prefix,
    std::string& error
);

}
