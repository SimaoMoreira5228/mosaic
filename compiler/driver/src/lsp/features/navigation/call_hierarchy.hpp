#pragma once

#include <string_view>

#include "lsp/protocol/json.hpp"
#include "lsp/protocol/position.hpp"
#include "run/pipeline.hpp"

namespace mosaic::lsp {

[[nodiscard]] Json prepare_call_hierarchy(
    const driver::Compilation& compilation,
    std::string_view document_uri,
    Position position
);

[[nodiscard]] Json call_hierarchy_incoming(driver::Compilation& compilation, const Json* item);

[[nodiscard]] Json call_hierarchy_outgoing(driver::Compilation& compilation, const Json* item);

}
