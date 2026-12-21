#pragma once

#include <string_view>
#include <vector>

#include "lsp/analysis/document_analysis.hpp"
#include "lsp/features/editing/code_actions.hpp"
#include "lsp/protocol/position.hpp"
#include "run/pipeline.hpp"

namespace mosaic::lsp {

struct ContractHooks {
    std::vector<CodeAction> (*code_actions)(
        const driver::Compilation& compilation,
        const std::vector<Document>& documents,
        std::string_view document_uri,
        Range range
    ) = nullptr;
    void (*diagnostics)(
        const driver::Compilation& compilation,
        const std::vector<Document>& documents,
        std::vector<FileDiagnostics>& files
    ) = nullptr;
};

bool is_contract_document(const Document& document);

void install_contract_hooks(ContractHooks hooks);

void append_contract_diagnostics(
    const driver::Compilation& compilation,
    const std::vector<Document>& documents,
    std::vector<FileDiagnostics>& files
);

std::vector<CodeAction> contract_code_actions(
    const driver::Compilation& compilation,
    const std::vector<Document>& documents,
    std::string_view document_uri,
    Range range
);

}
