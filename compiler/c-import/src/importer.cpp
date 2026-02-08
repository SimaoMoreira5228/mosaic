#include "importer.hpp"

#include <format>
#include <memory>
#include <string>
#include <unordered_set>
#include <vector>

#include "clang/AST/ASTConsumer.h"
#include "clang/AST/ASTContext.h"
#include "clang/AST/Decl.h"
#include "clang/AST/RecursiveASTVisitor.h"
#include "clang/Frontend/CompilerInstance.h"
#include "clang/Frontend/FrontendActions.h"
#include "clang/Tooling/Tooling.h"

namespace mosaic::c_import {

namespace {

bool mosaic_keyword(std::string_view name) {
    static constexpr std::string_view keywords[] = {
        "as",        "break", "const",  "continue", "defer",  "distinct", "else",   "enum",
        "extend",    "false", "fn",     "for",      "if",     "impl",     "import", "in",
        "interface", "let",   "loop",   "match",    "module", "move",     "mut",    "null",
        "pub",       "raw",   "return", "self",     "static", "struct",   "test",   "true",
        "try",       "type",  "unsafe", "var",      "while",
    };

    for (const std::string_view keyword : keywords) {
        if (name == keyword) {
            return true;
        }
    }
    return false;
}

bool map_type(clang::QualType type, std::string& out) {
    type = type.getUnqualifiedType();
    const clang::Type* raw = type.getTypePtr();
    if (raw == nullptr) {
        return false;
    }

    if (raw->isVoidType()) {
        out = "void";
        return true;
    }
    if (raw->isBooleanType()) {
        out = "bool";
        return true;
    }

    if (raw->isPointerType()) {
        const clang::QualType pointee = raw->getPointeeType();
        if (pointee->isVoidType()) {
            out = "raw<u8>";
            return true;
        }
        if (pointee->isFunctionType()) {
            return false;
        }

        std::string inner;
        if (!map_type(pointee, inner)) {
            return false;
        }
        out = std::format("raw<{}>", inner);
        return true;
    }

    if (raw->isEnumeralType()) {
        out = "c_int";
        return true;
    }

    const auto* builtin = type->getAs<clang::BuiltinType>();
    if (builtin == nullptr) {
        return false;
    }

    switch (builtin->getKind()) {
    case clang::BuiltinType::Char_S:
    case clang::BuiltinType::Char_U:
        out = "c_char";
        return true;
    case clang::BuiltinType::SChar:
        out = "i8";
        return true;
    case clang::BuiltinType::UChar:
        out = "u8";
        return true;
    case clang::BuiltinType::Short:
        out = "c_short";
        return true;
    case clang::BuiltinType::UShort:
        out = "c_ushort";
        return true;
    case clang::BuiltinType::Int:
        out = "c_int";
        return true;
    case clang::BuiltinType::UInt:
        out = "c_uint";
        return true;
    case clang::BuiltinType::Long:
        out = "c_long";
        return true;
    case clang::BuiltinType::ULong:
        out = "c_ulong";
        return true;
    case clang::BuiltinType::LongLong:
        out = "c_longlong";
        return true;
    case clang::BuiltinType::ULongLong:
        out = "c_ulonglong";
        return true;
    case clang::BuiltinType::Float:
        out = "c_float";
        return true;
    case clang::BuiltinType::Double:
        out = "c_double";
        return true;
    default:
        return false;
    }
}

class Visitor : public clang::RecursiveASTVisitor<Visitor> {
  public:
    explicit Visitor(std::string& out) : out_(out) {
    }

    // NOLINTNEXTLINE(bugprone-derived-method-shadowing-base-method)
    bool VisitFunctionDecl(clang::FunctionDecl* decl) {
        if (decl->isImplicit() || decl->hasBody() || decl->isVariadic()) {
            return true;
        }
        if (!decl->getLocation().isValid() || !decl->getDeclContext()->isTranslationUnit()) {
            return true;
        }
        if (!decl->isExternC()) {
            return true;
        }

        const std::string name = decl->getNameAsString();
        if (name.empty() || name.starts_with("_") || mosaic_keyword(name)) {
            return true;
        }
        if (!seen_.insert(name).second) {
            return true;
        }

        std::string result;
        if (!map_type(decl->getReturnType(), result)) {
            return true;
        }

        std::vector<std::string> params;
        for (const clang::ParmVarDecl* param : decl->parameters()) {
            std::string type;
            if (!map_type(param->getType(), type)) {
                return true;
            }
            params.push_back(std::move(type));
        }

        out_ += "pub fn ";
        out_ += name;
        out_ += '(';
        for (std::size_t i = 0; i < params.size(); ++i) {
            if (i > 0) {
                out_ += ", ";
            }
            out_ += std::format("a{}: {}", i, params[i]);
        }
        out_ += ')';
        if (result != "void") {
            out_ += std::format(" -> {}", result);
        }
        out_ += ";\n";
        return true;
    }

  private:
    std::string& out_;
    std::unordered_set<std::string> seen_;
};

class Consumer : public clang::ASTConsumer {
  public:
    explicit Consumer(std::string& out) : out_(out) {
    }

    void HandleTranslationUnit(clang::ASTContext& context) override {
        Visitor visitor(out_);
        visitor.TraverseDecl(context.getTranslationUnitDecl());
    }

  private:
    std::string& out_;
};

class Action : public clang::ASTFrontendAction {
  public:
    explicit Action(std::string& out) : out_(out) {
    }

    std::unique_ptr<clang::ASTConsumer>
    CreateASTConsumer(clang::CompilerInstance&, llvm::StringRef) override {
        return std::make_unique<Consumer>(out_);
    }

  private:
    std::string& out_;
};

}

std::optional<std::string> generate(
    std::string_view header,
    std::string_view module,
    std::span<const std::string> include_dirs,
    std::string& error
) {
    if (header.empty() || header.find('"') != std::string_view::npos ||
        header.find('\n') != std::string_view::npos) {
        error = "invalid C header path";
        return std::nullopt;
    }

    const std::string code = std::format("#include \"{}\"\n", header);
    std::vector<std::string> arguments{"-std=c11", "-Wno-everything"};
    for (const std::string& directory : include_dirs) {
        arguments.push_back(std::format("-I{}", directory));
    }

    std::string declarations;
    const bool ok = clang::tooling::runToolOnCodeWithArgs(
        std::make_unique<Action>(declarations),
        code,
        arguments,
        "mosaic_import.c"
    );

    if (!ok) {
        error = std::format("clang could not parse {}", header);
        return std::nullopt;
    }
    if (declarations.empty()) {
        error = std::format("{} has no importable functions", header);
        return std::nullopt;
    }

    return std::format("module {};\n\n{}", module, declarations);
}

}
