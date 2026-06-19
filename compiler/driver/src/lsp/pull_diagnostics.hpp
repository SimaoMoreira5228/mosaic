#pragma once

#include <string_view>

#include "lsp/diagnostics.hpp"
#include "lsp/json.hpp"

namespace mosaic::lsp {

[[nodiscard]] Json diagnostic_report(const DocumentAnalysis& analysis, std::string_view uri);

}
