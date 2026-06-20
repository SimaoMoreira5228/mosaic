#pragma once

#include <string_view>

#include "lsp/json.hpp"
#include "lsp/position.hpp"
#include "run/pipeline.hpp"

namespace mosaic::lsp {

[[nodiscard]] Json signature_help_result(
    const driver::Compilation& compilation,
    std::string_view document_uri,
    Position position
);

}
