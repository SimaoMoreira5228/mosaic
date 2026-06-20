#pragma once

#include <string_view>

namespace mosaic::driver {

[[nodiscard]] int explain_command(std::string_view code);

}
