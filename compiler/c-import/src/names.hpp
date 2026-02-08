#pragma once

#include <string>
#include <string_view>

namespace mosaic::c_import {

[[nodiscard]] bool keyword(std::string_view name);
[[nodiscard]] bool reserved(std::string_view name);
[[nodiscard]] bool listed(std::string_view name);
[[nodiscard]] bool identifier(std::string_view name);
[[nodiscard]] std::string sanitized(std::string_view name);

}
