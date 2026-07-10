#pragma once

#include <optional>
#include <string>
#include <string_view>

namespace mosaic::driver {

[[nodiscard]] int explain_command(std::string_view code);

[[nodiscard]] std::optional<std::string> explain_text(std::string_view code);

}
