#pragma once

#include <string_view>
#include <vector>

namespace clang {
class ASTContext;
class FunctionDecl;
}

namespace mosaic::c_contract {
struct ContractSet;
}

namespace mosaic::c_analyze {

struct Finding;
struct Summary;

void validate_contracts(
    clang::ASTContext& context,
    const c_contract::ContractSet& contracts,
    Summary& summary
);

void analyze_contract_calls(
    const clang::FunctionDecl& function,
    clang::ASTContext& context,
    const c_contract::ContractSet& contracts,
    std::string_view fallback_file,
    std::vector<Finding>& findings
);

}
