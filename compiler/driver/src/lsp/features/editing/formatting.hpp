#pragma once

#include <string_view>

#include "lsp/protocol/json.hpp"

namespace mosaic::lsp {

[[nodiscard]] Json formatting_result(std::string_view document_uri, std::string_view text);

}
