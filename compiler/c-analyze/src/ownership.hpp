#pragma once

#include <string_view>
#include <vector>

namespace clang {
class ASTContext;
class FunctionDecl;
}

namespace mosaic::c_analyze {

struct Finding;

void analyze_ownership(
    const clang::FunctionDecl& function,
    clang::ASTContext& context,
    std::string_view fallback_file,
    std::vector<Finding>& findings
);

}
