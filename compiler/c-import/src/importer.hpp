#pragma once

#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace mosaic::c_import {

std::optional<std::string> generate(
    std::string_view header,
    std::string_view module,
    std::span<const std::string> include_dirs,
    std::string& error
);

}
