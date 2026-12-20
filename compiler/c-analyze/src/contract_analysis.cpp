#include "contract_analysis.hpp"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <format>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "contract.hpp"
#include "summary.hpp"

#include "clang/AST/ASTContext.h"
#include "clang/AST/Decl.h"
#include "clang/AST/Expr.h"
#include "clang/AST/ExprCXX.h"
#include "clang/AST/Stmt.h"
#include "clang/AST/Type.h"
#include "clang/Basic/SourceManager.h"

namespace mosaic::c_analyze {

namespace {

struct Location {
    std::string file;
    std::uint32_t line = 0;
    std::uint32_t column = 0;
};

Location locate(
    const clang::SourceManager& sources,
    clang::SourceLocation location,
    std::string_view fallback
) {
    Location result;
    result.file = std::string(fallback);
    if (location.isInvalid()) {
        return result;
    }
    const clang::PresumedLoc presumed = sources.getPresumedLoc(sources.getExpansionLoc(location));
    if (presumed.isInvalid()) {
        return result;
    }
    result.file = presumed.getFilename();
    result.line = presumed.getLine();
    result.column = presumed.getColumn();
    return result;
}

std::string normalized_type(std::string_view text) {
    std::string out;
    std::string token;
    auto flush = [&]() {
        if (token == "const" || token == "volatile" || token == "struct" || token == "enum" ||
            token == "union" || token == "restrict") {
            token.clear();
            return;
        }
        out += token;
        token.clear();
    };
    for (const char character : text) {
        if (std::isalnum(static_cast<unsigned char>(character)) != 0 || character == '_') {
            token.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(character))));
            continue;
        }
        flush();
    }
    flush();
    return out;
}

std::size_t pointer_depth(std::string_view text) {
    std::size_t depth = 0;
    for (const char character : text) {
        if (character == '*') {
            ++depth;
        }
    }
    return depth;
}

bool contains_word(std::string_view text, std::string_view word) {
    const std::string normalized = normalized_type(text);
    return normalized.find(word) != std::string::npos;
}

std::string policy_type(const clang::QualType& type, clang::ASTContext& context) {
    return type.getAsString(context.getPrintingPolicy());
}

void add_contract_diagnostic(
    Summary& summary,
    const std::string& file,
    std::uint32_t line,
    std::uint32_t column,
    std::string message
) {
    summary.contract_error = true;
    summary.diagnostics.push_back(std::format("{}: error: {}", file, message));
    summary.structured.push_back(
        Diagnostic{
            .file = file,
            .message = std::move(message),
            .id = "E-CONTRACT-SIGNATURE",
            .line = line,
            .column = column,
            .severity = DiagnosticSeverity::Error,
        }
    );
}

bool role_matches(
    const c_contract::ArgFact& fact,
    const clang::QualType& type,
    clang::ASTContext& context,
    bool result,
    std::string& reason
) {
    const std::string printed = policy_type(type, context);
    const std::size_t depth = pointer_depth(printed);
    const std::string normalized = normalized_type(printed);
    const bool is_void = normalized == "void";
    switch (fact.role) {
    case c_contract::Role::Borrowed:
        return true;
    case c_contract::Role::BorrowedHandle:
    case c_contract::Role::BorrowedExclusiveHandle:
    case c_contract::Role::OwnedHandle:
        if (depth < 1) {
            reason = "expects a pointer argument or return type";
            return false;
        }
        break;
    case c_contract::Role::OutHandle:
    case c_contract::Role::OutNullableHandle:
    case c_contract::Role::OutInitialized:
        if (depth < 2) {
            reason = "expects an output pointer-to-pointer parameter";
            return false;
        }
        break;
    case c_contract::Role::OutPointer:
        if (depth < 1) {
            reason = "expects a pointer parameter";
            return false;
        }
        break;
    case c_contract::Role::CString:
    case c_contract::Role::CStringView:
        if (depth < 1 || !contains_word(printed, "char")) {
            reason = "expects a C string pointer";
            return false;
        }
        break;
    case c_contract::Role::StatusCode:
        if (!type->isIntegralOrEnumerationType()) {
            reason = "expects an integer or enum status";
            return false;
        }
        break;
    case c_contract::Role::RawPointer:
        if (depth < 1) {
            reason = "expects a pointer";
            return false;
        }
        break;
    case c_contract::Role::Scalar:
        return true;
    case c_contract::Role::Void:
        if (result) {
            if (!is_void) {
                reason = "expects a void result";
                return false;
            }
            return true;
        }
        reason = "`void` is not a parameter role";
        return false;
    }
    if ((fact.role == c_contract::Role::BorrowedHandle ||
         fact.role == c_contract::Role::BorrowedExclusiveHandle ||
         fact.role == c_contract::Role::OwnedHandle || fact.role == c_contract::Role::OutHandle ||
         fact.role == c_contract::Role::OutNullableHandle ||
         fact.role == c_contract::Role::OutInitialized) &&
        !fact.params.empty()) {
        const std::string expected = normalized_type(fact.params.front());
        std::string base = normalized;
        if (!expected.empty() && base.find(expected) == std::string::npos) {
            reason = std::format("expects handle type `{}`", fact.params.front());
            return false;
        }
    }
    return true;
}

std::map<std::string, const clang::FunctionDecl*>
collect_all_functions(clang::ASTContext& context) {
    std::map<std::string, const clang::FunctionDecl*> functions;
    for (const clang::Decl* declaration : context.getTranslationUnitDecl()->decls()) {
        const auto* function = llvm::dyn_cast<clang::FunctionDecl>(declaration);
        if (function == nullptr || function->getNameAsString().empty()) {
            continue;
        }
        const std::string name = function->getNameAsString();
        const auto found = functions.find(name);
        if (found == functions.end() || !found->second->isThisDeclarationADefinition()) {
            functions[name] = function;
        }
    }
    return functions;
}

class ContractCallWalker {
  public:
    ContractCallWalker(
        const clang::FunctionDecl& function,
        const clang::SourceManager& sources,
        std::string_view fallback,
        const c_contract::ContractSet& contracts,
        std::vector<Finding>& findings
    ) :
        function_(function), sources_(sources), fallback_(fallback), contracts_(contracts),
        findings_(findings) {
    }

    void run() {
        if (const clang::Stmt* body = function_.getBody()) {
            visit(body, false);
        }
    }

  private:
    void visit(const clang::Stmt* statement, bool discarded) {
        if (statement == nullptr) {
            return;
        }
        if (llvm::isa<clang::Expr>(statement) && discarded) {
            if (const auto* call = llvm::dyn_cast<clang::CallExpr>(statement)) {
                inspect_call(*call, true);
                for (const clang::Expr* argument : call->arguments()) {
                    visit(argument, false);
                }
                if (const clang::Expr* callee = call->getCallee()) {
                    visit(callee, false);
                }
                return;
            }
            if (const auto* parens = llvm::dyn_cast<clang::ParenExpr>(statement)) {
                visit(parens->getSubExpr(), true);
                return;
            }
            if (const auto* cleanups = llvm::dyn_cast<clang::ExprWithCleanups>(statement)) {
                visit(cleanups->getSubExpr(), true);
                return;
            }
            if (const auto* cast = llvm::dyn_cast<clang::CStyleCastExpr>(statement)) {
                visit(cast->getSubExpr(), true);
                return;
            }
            if (const auto* cast = llvm::dyn_cast<clang::ImplicitCastExpr>(statement)) {
                const bool to_void = cast->getType()->isVoidType();
                visit(cast->getSubExpr(), to_void);
                return;
            }
        }
        if (const auto* compound = llvm::dyn_cast<clang::CompoundStmt>(statement)) {
            for (const clang::Stmt* child : compound->body()) {
                visit(child, llvm::isa<clang::Expr>(child));
            }
            return;
        }
        if (const auto* call = llvm::dyn_cast<clang::CallExpr>(statement)) {
            inspect_call(*call, discarded);
            for (const clang::Expr* argument : call->arguments()) {
                visit(argument, false);
            }
            if (const clang::Expr* callee = call->getCallee()) {
                visit(callee, false);
            }
            return;
        }
        if (const auto* parens = llvm::dyn_cast<clang::ParenExpr>(statement)) {
            visit(parens->getSubExpr(), discarded);
            return;
        }
        if (const auto* cleanups = llvm::dyn_cast<clang::ExprWithCleanups>(statement)) {
            visit(cleanups->getSubExpr(), discarded);
            return;
        }
        if (const auto* cast = llvm::dyn_cast<clang::CStyleCastExpr>(statement)) {
            visit(cast->getSubExpr(), discarded);
            return;
        }
        if (const auto* cast = llvm::dyn_cast<clang::ImplicitCastExpr>(statement)) {
            const bool to_void = cast->getType()->isVoidType();
            visit(cast->getSubExpr(), discarded && to_void);
            return;
        }
        for (const clang::Stmt* child : statement->children()) {
            if (child != nullptr) {
                visit(child, false);
            }
        }
    }

    void inspect_call(const clang::CallExpr& call, bool discarded) {
        if (!discarded) {
            return;
        }
        const clang::FunctionDecl* callee = call.getDirectCallee();
        if (callee == nullptr || call.getType()->isVoidType()) {
            return;
        }
        const c_contract::LoadedContract* owner = nullptr;
        const c_contract::FunctionContract* contract =
            c_contract::find_function(contracts_, callee->getNameAsString(), &owner);
        if (contract == nullptr || owner == nullptr || !contract->has_conditional_release()) {
            return;
        }
        const Location where = locate(sources_, call.getBeginLoc(), fallback_);
        Finding finding;
        finding.function = function_.getNameAsString();
        finding.file = where.file;
        finding.line = where.line;
        finding.column = where.column;
        finding.code = "CA200";
        finding.severity = FindingSeverity::Warning;
        finding.evidence = owner->contract.provenance == c_contract::Provenance::Reviewed
            ? EvidenceClass::Reviewed
            : EvidenceClass::Inferred;
        finding.contract = owner->contract.name;
        finding.contract_hash = owner->hash;
        finding.message = std::format(
            "result of `{}` is ignored; {} contract `{}` requires checking status for "
            "conditional close/release behavior",
            callee->getNameAsString(),
            c_contract::provenance_name(owner->contract.provenance),
            owner->contract.name
        );
        finding.supporting_locations.push_back(
            SupportingLocation{
                .file = owner->path,
                .line = contract->line,
                .column = contract->column,
                .role = "contract",
                .detail = std::format(
                    "fn {} [{}]",
                    contract->name,
                    c_contract::provenance_name(owner->contract.provenance)
                ),
            }
        );
        for (const c_contract::Clause& clause : contract->ensures) {
            finding.supporting_locations.push_back(
                SupportingLocation{
                    .file = owner->path,
                    .line = clause.line,
                    .column = clause.column,
                    .role = "ensures",
                    .detail = clause.canonical(),
                }
            );
        }
        findings_.push_back(std::move(finding));
    }

    const clang::FunctionDecl& function_;
    const clang::SourceManager& sources_;
    std::string_view fallback_;
    const c_contract::ContractSet& contracts_;
    std::vector<Finding>& findings_;
};

}

void validate_contracts(
    clang::ASTContext& context,
    const c_contract::ContractSet& contracts,
    Summary& summary
) {
    const std::map<std::string, const clang::FunctionDecl*> functions =
        collect_all_functions(context);
    const clang::SourceManager& sources = context.getSourceManager();
    for (const c_contract::LoadedContract& loaded : contracts.contracts) {
        for (const c_contract::FunctionContract& contract : loaded.contract.functions) {
            const auto found = functions.find(contract.name);
            if (found == functions.end()) {
                add_contract_diagnostic(
                    summary,
                    loaded.path,
                    contract.line,
                    contract.column,
                    std::format(
                        "contract `{}` function `{}` is not declared in the parsed C translation "
                        "unit",
                        loaded.contract.name,
                        contract.name
                    )
                );
                continue;
            }
            const clang::FunctionDecl& declaration = *found->second;
            const Location declaration_location =
                locate(sources, declaration.getLocation(), summary.path);
            const std::size_t parameter_count = declaration.getNumParams();
            if (parameter_count != contract.args.size()) {
                add_contract_diagnostic(
                    summary,
                    loaded.path,
                    contract.line,
                    contract.column,
                    std::format(
                        "contract `{}` function `{}` declares {} argument(s) but C declaration has "
                        "{} parameter(s) at {}:{}",
                        loaded.contract.name,
                        contract.name,
                        contract.args.size(),
                        parameter_count,
                        declaration_location.file,
                        declaration_location.line
                    )
                );
                continue;
            }
            for (std::size_t index = 0; index < parameter_count; ++index) {
                const clang::ParmVarDecl* parameter =
                    declaration.getParamDecl(static_cast<unsigned>(index));
                std::string reason;
                if (!role_matches(
                        contract.args[index],
                        parameter->getType(),
                        context,
                        false,
                        reason
                    )) {
                    add_contract_diagnostic(
                        summary,
                        loaded.path,
                        contract.line,
                        contract.column,
                        std::format(
                            "contract `{}` function `{}` argument {} ({}) is incompatible with "
                            "`{}` "
                            "at {}:{}: {}",
                            loaded.contract.name,
                            contract.name,
                            index,
                            contract.args[index].canonical(),
                            policy_type(parameter->getType(), context),
                            declaration_location.file,
                            declaration_location.line,
                            reason
                        )
                    );
                }
            }
            std::string reason;
            if (!role_matches(
                    contract.result,
                    declaration.getReturnType(),
                    context,
                    true,
                    reason
                )) {
                add_contract_diagnostic(
                    summary,
                    loaded.path,
                    contract.line,
                    contract.column,
                    std::format(
                        "contract `{}` function `{}` result ({}) is incompatible with `{}` at "
                        "{}:{}: {}",
                        loaded.contract.name,
                        contract.name,
                        contract.result.canonical(),
                        policy_type(declaration.getReturnType(), context),
                        declaration_location.file,
                        declaration_location.line,
                        reason
                    )
                );
            }
        }
    }
}

void analyze_contract_calls(
    const clang::FunctionDecl& function,
    clang::ASTContext& context,
    const c_contract::ContractSet& contracts,
    std::string_view fallback_file,
    std::vector<Finding>& findings
) {
    ContractCallWalker
        walker(function, context.getSourceManager(), fallback_file, contracts, findings);
    walker.run();
}

}
