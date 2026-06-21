#pragma once

#include <string_view>

#include "lsp/protocol/json.hpp"
#include "lsp/protocol/position.hpp"
#include "run/pipeline.hpp"

namespace mosaic::lsp {

[[nodiscard]] Json document_highlights_result(
    const driver::Compilation& compilation,
    std::string_view document_uri,
    Position position
);

}
