#pragma once

#include <string_view>

namespace mosaic::fmt {

[[nodiscard]] bool same_token_stream(std::string_view before, std::string_view after);

}
