#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "lsp/json.hpp"

namespace mosaic::lsp {

struct Document {
    std::string uri;
    std::string text;
    std::int64_t version = 0;
};

struct FileDiagnostics {
    std::string uri;
    Json items;
};

struct DocumentAnalysis {
    std::vector<FileDiagnostics> files;
    std::string error;
};

[[nodiscard]] DocumentAnalysis analyze_document(const Document& document);

}
