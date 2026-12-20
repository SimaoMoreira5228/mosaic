#include "lsp/analysis/contracts.hpp"

#include <string_view>
#include <utility>
#include <vector>

namespace mosaic::lsp {

namespace {

ContractHooks hooks{};

}

void install_contract_hooks(ContractHooks hooks_value) {
    hooks = hooks_value;
}

void append_contract_diagnostics(
    const driver::Compilation& compilation,
    const std::vector<Document>& documents,
    std::vector<FileDiagnostics>& files
) {
    if (hooks.diagnostics != nullptr) {
        hooks.diagnostics(compilation, documents, files);
    }
}

std::vector<CodeAction> contract_code_actions(
    const driver::Compilation& compilation,
    const std::vector<Document>& documents,
    std::string_view document_uri,
    Range range
) {
    if (hooks.code_actions != nullptr) {
        return hooks.code_actions(compilation, documents, document_uri, range);
    }
    return {};
}

}
