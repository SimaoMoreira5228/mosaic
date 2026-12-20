#pragma once

#include <string_view>

#include "lsp/protocol/json.hpp"
#include "lsp/protocol/position.hpp"
#include "run/pipeline.hpp"

namespace mosaic::lsp {

struct InlayHintSettings {
    bool types = true;
    bool parameters = true;
    bool cleanup = false;
    bool defers = false;
    bool try_conversions = false;
};

[[nodiscard]] Json inlay_hints_result(
    driver::Compilation& compilation,
    std::string_view document_uri,
    Range range,
    const InlayHintSettings& settings
);

}
