#pragma once

#include <string_view>

#include "lsp/protocol/json.hpp"
#include "run/pipeline.hpp"

namespace mosaic::lsp {

[[nodiscard]] Json
code_lens_result(driver::Compilation& compilation, std::string_view document_uri);

}
