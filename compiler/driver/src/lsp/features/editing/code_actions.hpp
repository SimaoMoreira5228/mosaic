#pragma once

#include <string>
#include <string_view>
#include <vector>

#include "lsp/analysis/document_analysis.hpp"
#include "lsp/features/navigation/references.hpp"
#include "lsp/protocol/position.hpp"
#include "run/pipeline.hpp"

namespace mosaic::lsp {

struct CodeAction {
    std::string title;
    WorkspaceEdit edit;
};

[[nodiscard]] std::vector<CodeAction> code_actions(
    const driver::Compilation& compilation,
    const std::vector<Document>& documents,
    std::string_view document_uri,
    Range range
);

}
