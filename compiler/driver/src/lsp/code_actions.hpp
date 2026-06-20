#pragma once

#include <string>
#include <string_view>
#include <vector>

#include "lsp/position.hpp"
#include "lsp/references.hpp"
#include "run/pipeline.hpp"

namespace mosaic::lsp {

struct CodeAction {
    std::string title;
    WorkspaceEdit edit;
};

[[nodiscard]] std::vector<CodeAction>
code_actions(const driver::Compilation& compilation, std::string_view document_uri, Range range);

}
