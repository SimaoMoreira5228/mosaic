#pragma once

#include <string_view>

#include "lsp/json.hpp"
#include "run/pipeline.hpp"

namespace mosaic::lsp {

[[nodiscard]] Json
folding_ranges_result(const driver::Compilation& compilation, std::string_view document_uri);

}
