#pragma once

#include <vector>

#include "lsp/analysis/document_analysis.hpp"

namespace mosaic::lsp {

void collect_c_diagnostics(
    const std::vector<Document>& documents,
    std::vector<FileDiagnostics>& files
);

}
