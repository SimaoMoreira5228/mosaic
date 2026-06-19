#pragma once

#include <string_view>

#include "lsp/json.hpp"
#include "pipeline.hpp"

namespace mosaic::lsp {

[[nodiscard]] Json
workspace_symbols_result(const driver::Compilation& compilation, std::string_view query);

}
