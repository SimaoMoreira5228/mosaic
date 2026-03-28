#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "lsp/diagnostics.hpp"
#include "lsp/position.hpp"

namespace mosaic::lsp {

struct CompletionItem {
    std::string label;
    std::string detail;
    std::int64_t kind = 6;
};

[[nodiscard]] std::vector<CompletionItem>
complete(const std::vector<Document>& documents, std::string_view document_uri, Position position);

}
