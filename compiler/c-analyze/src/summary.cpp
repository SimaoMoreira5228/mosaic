#include "summary.hpp"

#include "contract_analysis.hpp"
#include "ownership.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#include "clang/AST/ASTConsumer.h"
#include "clang/AST/ASTContext.h"
#include "clang/AST/Decl.h"
#include "clang/AST/Expr.h"
#include "clang/AST/Stmt.h"
#include "clang/Basic/Diagnostic.h"
#include "clang/Basic/SourceManager.h"
#include "clang/Frontend/CompilerInstance.h"
#include "clang/Frontend/FrontendActions.h"
#include "clang/Lex/MacroInfo.h"
#include "clang/Lex/Preprocessor.h"
#include "clang/Tooling/Tooling.h"
#include "llvm/ADT/SmallString.h"
#include "llvm/Support/Casting.h"

namespace mosaic::c_analyze {

namespace {

bool read_file(const std::string& path, std::string& out) {
    std::error_code error;
    if (!std::filesystem::is_regular_file(std::filesystem::path(path), error)) {
        return false;
    }
    std::ifstream stream(path, std::ios::binary);
    if (!stream) {
        return false;
    }
    out.assign(std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>());
    return true;
}

bool in_main_file(const clang::SourceManager& sources, clang::SourceLocation location) {
    if (location.isInvalid()) {
        return false;
    }
    return sources.isWrittenInMainFile(sources.getExpansionLoc(location));
}

bool allocator_name(std::string_view name) {
    return name == "malloc" || name == "calloc" || name == "realloc" || name == "free" ||
        name.ends_with("_alloc") || name.ends_with("_free");
}

StorageClass merge_storage(StorageClass left, StorageClass right) {
    if (left == StorageClass::Static || right == StorageClass::Static) {
        return StorageClass::Static;
    }
    if (left == StorageClass::Extern || right == StorageClass::Extern) {
        return StorageClass::Extern;
    }
    return StorageClass::None;
}

void inspect_statement(const clang::Stmt& statement, FunctionSummary& summary) {
    if (const auto* call = llvm::dyn_cast<clang::CallExpr>(&statement)) {
        if (const clang::FunctionDecl* callee = call->getDirectCallee()) {
            const std::string name = callee->getNameAsString();
            summary.callees.push_back(name);
            if (allocator_name(name)) {
                summary.allocators.push_back(name);
            }
        } else {
            summary.indirect_calls = true;
        }
    }
    if (llvm::isa<clang::GCCAsmStmt>(statement) || llvm::isa<clang::MSAsmStmt>(statement)) {
        summary.inline_assembly = true;
    }
    for (const clang::Stmt* child : statement.children()) {
        if (child != nullptr) {
            inspect_statement(*child, summary);
        }
    }
}

void sort_unique(std::vector<std::string>& values) {
    std::sort(values.begin(), values.end());
    values.erase(std::unique(values.begin(), values.end()), values.end());
}

FunctionSummary function_summary(const clang::FunctionDecl& function, clang::ASTContext& context) {
    const clang::PrintingPolicy policy = context.getPrintingPolicy();
    FunctionSummary summary;
    summary.name = function.getNameAsString();
    summary.return_type = function.getReturnType().getAsString(policy);
    summary.parameter_types.reserve(function.getNumParams());
    for (const clang::ParmVarDecl* parameter : function.parameters()) {
        summary.parameter_types.push_back(parameter->getType().getAsString(policy));
    }
    summary.has_body = function.hasBody();
    switch (function.getStorageClass()) {
    case clang::SC_Static:
        summary.storage_class = StorageClass::Static;
        break;
    case clang::SC_Extern:
        summary.storage_class = StorageClass::Extern;
        break;
    default:
        summary.storage_class = StorageClass::None;
        break;
    }

    if (const clang::Stmt* body = function.getBody()) {
        inspect_statement(*body, summary);
    }

    sort_unique(summary.callees);
    sort_unique(summary.allocators);
    summary.tier = summary.has_body && !summary.inline_assembly && !summary.indirect_calls
        ? Tier::A
        : Tier::Summary;
    return summary;
}

void collect_declarations(
    clang::ASTContext& context,
    Summary& summary,
    const c_contract::ContractSet* contracts
) {
    const clang::SourceManager& sources = context.getSourceManager();
    const clang::PrintingPolicy policy = context.getPrintingPolicy();
    std::map<std::string, FunctionSummary> functions;
    std::map<std::string, GlobalSummary> globals;
    std::map<std::string, RecordSummary> records;
    std::map<std::string, EnumSummary> enums;

    for (clang::Decl* declaration : context.getTranslationUnitDecl()->decls()) {
        if (!in_main_file(sources, declaration->getLocation())) {
            continue;
        }
        if (auto* function = llvm::dyn_cast<clang::FunctionDecl>(declaration)) {
            FunctionSummary candidate = function_summary(*function, context);
            if (candidate.has_body && candidate.tier == Tier::A) {
                analyze_ownership(*function, context, summary.path, summary.findings);
            }
            if (candidate.has_body && contracts != nullptr) {
                analyze_contract_calls(
                    *function,
                    context,
                    *contracts,
                    summary.path,
                    summary.findings
                );
            }
            const auto found = functions.find(candidate.name);
            if (found == functions.end()) {
                functions.emplace(candidate.name, std::move(candidate));
                continue;
            }
            FunctionSummary& existing = found->second;
            if (candidate.has_body && !existing.has_body) {
                candidate.storage_class =
                    merge_storage(candidate.storage_class, existing.storage_class);
                existing = std::move(candidate);
            } else {
                existing.storage_class =
                    merge_storage(existing.storage_class, candidate.storage_class);
            }
            continue;
        }
        if (auto* variable = llvm::dyn_cast<clang::VarDecl>(declaration)) {
            if (variable->getDeclName().isEmpty()) {
                continue;
            }
            GlobalSummary candidate{
                .name = variable->getNameAsString(),
                .type = variable->getType().getAsString(policy),
                .is_static = variable->getStorageClass() == clang::SC_Static,
            };
            globals.try_emplace(candidate.name, std::move(candidate));
            continue;
        }
        if (auto* record = llvm::dyn_cast<clang::RecordDecl>(declaration)) {
            const std::string name = record->getNameAsString();
            if (name.empty()) {
                continue;
            }
            const auto entry =
                records.try_emplace(name, RecordSummary{.name = name, .complete = false});
            entry.first->second.complete =
                entry.first->second.complete || record->isCompleteDefinition();
            continue;
        }
        if (auto* enumeration = llvm::dyn_cast<clang::EnumDecl>(declaration)) {
            const std::string name = enumeration->getNameAsString();
            if (name.empty()) {
                continue;
            }
            const auto entry =
                enums.try_emplace(name, EnumSummary{.name = name, .complete = false});
            entry.first->second.complete =
                entry.first->second.complete || enumeration->isCompleteDefinition();
        }
    }

    summary.functions.reserve(functions.size());
    for (auto& entry : functions) {
        summary.functions.push_back(std::move(entry.second));
    }
    summary.globals.reserve(globals.size());
    for (auto& entry : globals) {
        summary.globals.push_back(std::move(entry.second));
    }
    summary.records.reserve(records.size());
    for (auto& entry : records) {
        summary.records.push_back(std::move(entry.second));
    }
    summary.enums.reserve(enums.size());
    for (auto& entry : enums) {
        summary.enums.push_back(std::move(entry.second));
    }
    std::sort(
        summary.findings.begin(),
        summary.findings.end(),
        [](const Finding& left, const Finding& right) {
            return std::tie(
                       left.file,
                       left.line,
                       left.column,
                       left.code,
                       left.function,
                       left.message
                   ) <
                std::tie(
                       right.file,
                       right.line,
                       right.column,
                       right.code,
                       right.function,
                       right.message
                );
        }
    );
}

void collect_macros(const clang::Preprocessor& preprocessor, Summary& summary) {
    const clang::SourceManager& sources = preprocessor.getSourceManager();
    for (auto macro = preprocessor.macro_begin(); macro != preprocessor.macro_end(); ++macro) {
        const clang::MacroInfo* info = preprocessor.getMacroInfo(macro->first);
        if (info == nullptr || !in_main_file(sources, info->getDefinitionLoc())) {
            continue;
        }
        summary.macros.push_back(
            MacroSummary{
                .name = macro->first->getName().str(),
                .function_like = info->isFunctionLike(),
            }
        );
    }
    std::sort(
        summary.macros.begin(),
        summary.macros.end(),
        [](const MacroSummary& left, const MacroSummary& right) {
            return left.name < right.name;
        }
    );
}

std::string_view severity_name(clang::DiagnosticsEngine::Level level) {
    switch (level) {
    case clang::DiagnosticsEngine::Ignored:
        return "ignored";
    case clang::DiagnosticsEngine::Note:
        return "note";
    case clang::DiagnosticsEngine::Remark:
        return "remark";
    case clang::DiagnosticsEngine::Warning:
        return "warning";
    case clang::DiagnosticsEngine::Error:
        return "error";
    case clang::DiagnosticsEngine::Fatal:
        return "fatal error";
    }
    return "diagnostic";
}

DiagnosticSeverity severity_kind(clang::DiagnosticsEngine::Level level) {
    switch (level) {
    case clang::DiagnosticsEngine::Remark:
        return DiagnosticSeverity::Remark;
    case clang::DiagnosticsEngine::Warning:
        return DiagnosticSeverity::Warning;
    case clang::DiagnosticsEngine::Error:
        return DiagnosticSeverity::Error;
    case clang::DiagnosticsEngine::Fatal:
        return DiagnosticSeverity::Fatal;
    default:
        return DiagnosticSeverity::Note;
    }
}

class Diagnostics : public clang::DiagnosticConsumer {
  public:
    Diagnostics(clang::CompilerInstance& instance, Summary& summary) :
        instance_(instance), summary_(summary) {
    }

    void HandleDiagnostic(
        clang::DiagnosticsEngine::Level level,
        const clang::Diagnostic& diagnostic
    ) override {
        if (level == clang::DiagnosticsEngine::Ignored) {
            return;
        }
        summary_.had_diagnostics = true;
        if (level == clang::DiagnosticsEngine::Warning) {
            ++NumWarnings;
        } else if (
            level == clang::DiagnosticsEngine::Error || level == clang::DiagnosticsEngine::Fatal
        ) {
            ++NumErrors;
        }

        llvm::SmallString<256> text;
        diagnostic.FormatDiagnostic(text);

        std::string message = summary_.path;
        message += ": ";
        message += severity_name(level);
        message += ": ";
        message.append(text.data(), text.size());
        summary_.diagnostics.push_back(std::move(message));

        Diagnostic record;
        record.message.assign(text.data(), text.size());
        record.severity = severity_kind(level);
        const unsigned id = diagnostic.getID();
        const llvm::StringRef option =
            instance_.getDiagnostics().getDiagnosticIDs()->getWarningOptionForDiag(id);
        if (option.empty()) {
            record.id = std::to_string(id);
        } else {
            record.id = option.str();
        }

        const clang::SourceLocation location = diagnostic.getLocation();
        if (location.isValid()) {
            const clang::SourceManager& sources = instance_.getSourceManager();
            const clang::PresumedLoc presumed =
                sources.getPresumedLoc(sources.getExpansionLoc(location));
            if (!presumed.isInvalid()) {
                record.file = presumed.getFilename();
                record.line = presumed.getLine();
                record.column = presumed.getColumn();
            }
        }
        summary_.structured.push_back(std::move(record));
    }

  private:
    clang::CompilerInstance& instance_;
    Summary& summary_;
};

class Consumer : public clang::ASTConsumer {
  public:
    Consumer(
        const clang::Preprocessor& preprocessor,
        Summary& summary,
        const c_contract::ContractSet* contracts
    ) : preprocessor_(preprocessor), summary_(summary), contracts_(contracts) {
    }

    void HandleTranslationUnit(clang::ASTContext& context) override {
        collect_declarations(context, summary_, contracts_);
        collect_macros(preprocessor_, summary_);
        if (contracts_ != nullptr) {
            validate_contracts(context, *contracts_, summary_);
        }
    }

  private:
    const clang::Preprocessor& preprocessor_;
    Summary& summary_;
    const c_contract::ContractSet* contracts_;
};

class Action : public clang::ASTFrontendAction {
  public:
    Action(Summary& summary, const c_contract::ContractSet* contracts) :
        summary_(summary), contracts_(contracts) {
    }

    std::unique_ptr<clang::ASTConsumer>
    CreateASTConsumer(clang::CompilerInstance& instance, llvm::StringRef) override {
        return std::make_unique<Consumer>(instance.getPreprocessor(), summary_, contracts_);
    }

    bool BeginSourceFileAction(clang::CompilerInstance& instance) override {
        instance.getDiagnostics().setClient(new Diagnostics(instance, summary_), true);
        return true;
    }

  private:
    Summary& summary_;
    const c_contract::ContractSet* contracts_;
};

}

Summary
summarize_source(std::string_view source_path, std::string_view code, const Options& options) {
    Summary summary;
    summary.path = std::string(source_path);

    std::vector<std::string> arguments{
        "-x",
        "c",
    };
    if (!options.standard.empty()) {
        arguments.push_back("-std=" + options.standard);
    }
#ifdef MOSAIC_CLANG_RESOURCE_DIR
    arguments.push_back("-resource-dir=" MOSAIC_CLANG_RESOURCE_DIR);
#endif
    if (!options.target.empty()) {
        arguments.push_back("--target=" + options.target);
    }
    if (!options.sysroot.empty()) {
        arguments.push_back("--sysroot=" + options.sysroot);
    }
    for (const std::string& define : options.defines) {
        arguments.push_back("-D" + define);
    }
    for (const std::string& undefine : options.undefines) {
        arguments.push_back("-U" + undefine);
    }
    for (const std::string& directory : options.include_dirs) {
        arguments.push_back("-I" + directory);
    }

    const bool ok = clang::tooling::runToolOnCodeWithArgs(
        std::make_unique<Action>(summary, options.contracts),
        std::string(code),
        arguments,
        summary.path
    );
    if (!ok) {
        summary.error = "clang could not parse the input";
    }
    return summary;
}

Summary summarize(std::string_view source_path, const Options& options) {
    Summary summary;
    summary.path = std::string(source_path);

    std::string code;
    if (!read_file(summary.path, code)) {
        summary.error = "cannot read input file";
        return summary;
    }

    return summarize_source(source_path, code, options);
}

const char* tier_name(Tier tier) {
    return tier == Tier::A ? "A" : "summary";
}

const char* storage_class_name(StorageClass storage_class) {
    switch (storage_class) {
    case StorageClass::Static:
        return "static";
    case StorageClass::Extern:
        return "extern";
    case StorageClass::None:
        return "none";
    }
    return "none";
}

const char* diagnostic_severity_name(DiagnosticSeverity severity) {
    switch (severity) {
    case DiagnosticSeverity::Note:
        return "note";
    case DiagnosticSeverity::Remark:
        return "remark";
    case DiagnosticSeverity::Warning:
        return "warning";
    case DiagnosticSeverity::Error:
        return "error";
    case DiagnosticSeverity::Fatal:
        return "fatal error";
    }
    return "note";
}

const char* finding_severity_name(FindingSeverity severity) {
    switch (severity) {
    case FindingSeverity::Warning:
        return "warning";
    case FindingSeverity::Error:
        return "error";
    }
    return "warning";
}

const char* evidence_class_name(EvidenceClass evidence) {
    switch (evidence) {
    case EvidenceClass::Proved:
        return "proved";
    case EvidenceClass::Potential:
        return "potential";
    case EvidenceClass::Unknown:
        return "unknown";
    case EvidenceClass::Reviewed:
        return "reviewed";
    case EvidenceClass::Inferred:
        return "inferred";
    }
    return "unknown";
}

}
