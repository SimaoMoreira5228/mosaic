#pragma once

#include <string_view>

#include "lsp/analysis/document_analysis.hpp"
#include "lsp/protocol/json.hpp"

namespace mosaic::lsp {

[[nodiscard]] Json diagnostic_report(const DocumentAnalysis& analysis, std::string_view uri);

}
