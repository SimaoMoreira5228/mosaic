#pragma once

#include <span>
#include <string_view>

#include "lsp/protocol/json.hpp"
#include "run/pipeline.hpp"

namespace mosaic::lsp {

[[nodiscard]] std::span<const std::string_view> semantic_token_types();

[[nodiscard]] Json
semantic_tokens_result(const driver::Compilation& compilation, std::string_view document_uri);

}
