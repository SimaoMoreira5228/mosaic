#include "importer.hpp"

#include <format>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "translation.hpp"
#include "clang/AST/ASTConsumer.h"
#include "clang/AST/ASTContext.h"
#include "clang/Frontend/CompilerInstance.h"
#include "clang/Frontend/FrontendActions.h"
#include "clang/Lex/Preprocessor.h"
#include "clang/Tooling/Tooling.h"

namespace mosaic::c_import {

namespace {

class Consumer : public clang::ASTConsumer {
  public:
    Consumer(
        const clang::Preprocessor& preprocessor,
        std::string& out,
        std::string& accessor_decls,
        std::string& accessor_defs,
        std::vector<InterpWrapper>& interp_wrappers,
        std::string_view module,
        std::string_view header,
        std::string_view strip_prefix,
        std::vector<std::string>& limitations
    ) :
        preprocessor_(preprocessor), out_(out), accessor_decls_(accessor_decls),
        accessor_defs_(accessor_defs), interp_wrappers_(interp_wrappers), module_(module),
        header_(header), strip_prefix_(strip_prefix), limitations_(limitations) {
    }

    void HandleTranslationUnit(clang::ASTContext& context) override {
        Translation translation(
            context,
            preprocessor_,
            out_,
            accessor_decls_,
            accessor_defs_,
            interp_wrappers_,
            module_,
            header_,
            strip_prefix_
        );
        translation.run();
        for (const std::string& limitation : translation.limitations()) {
            limitations_.push_back(limitation);
        }
    }

  private:
    const clang::Preprocessor& preprocessor_;
    std::string& out_;
    std::string& accessor_decls_;
    std::string& accessor_defs_;
    std::vector<InterpWrapper>& interp_wrappers_;
    std::string module_;
    std::string_view header_;
    std::string_view strip_prefix_;
    std::vector<std::string>& limitations_;
};

class Action : public clang::ASTFrontendAction {
  public:
    Action(
        std::string& out,
        std::string& accessor_decls,
        std::string& accessor_defs,
        std::vector<InterpWrapper>& interp_wrappers,
        std::string_view module,
        std::string_view header,
        std::string_view strip_prefix,
        std::vector<std::string>& limitations
    ) :
        out_(out), accessor_decls_(accessor_decls), accessor_defs_(accessor_defs),
        interp_wrappers_(interp_wrappers), module_(module), header_(header),
        strip_prefix_(strip_prefix), limitations_(limitations) {
    }

    std::unique_ptr<clang::ASTConsumer>
    CreateASTConsumer(clang::CompilerInstance& instance, llvm::StringRef) override {
        return std::make_unique<Consumer>(
            instance.getPreprocessor(),
            out_,
            accessor_decls_,
            accessor_defs_,
            interp_wrappers_,
            module_,
            header_,
            strip_prefix_,
            limitations_
        );
    }

  private:
    std::string& out_;
    std::string& accessor_decls_;
    std::string& accessor_defs_;
    std::vector<InterpWrapper>& interp_wrappers_;
    std::string module_;
    std::string_view header_;
    std::string_view strip_prefix_;
    std::vector<std::string>& limitations_;
};

}

std::optional<Generated> generate(
    std::string_view header,
    std::string_view module,
    std::span<const std::string> include_dirs,
    std::span<const std::string> defines,
    std::string_view standard,
    std::string_view target,
    std::string_view sysroot,
    std::string_view resource_dir,
    std::string_view strip_prefix,
    std::string& error
) {
    if (header.empty() || header.find('"') != std::string_view::npos ||
        header.find('\n') != std::string_view::npos) {
        error = "invalid C header path";
        return std::nullopt;
    }

    const std::string code = std::format("#include \"{}\"\n", header);
    std::vector<std::string> arguments{
        std::format("-std={}", standard),
        "-Wno-everything",
    };
    if (!resource_dir.empty()) {
        arguments.push_back(std::format("-resource-dir={}", resource_dir));
    }
    if (!target.empty()) {
        arguments.push_back(std::format("--target={}", target));
    }
    if (!sysroot.empty()) {
        arguments.push_back(std::format("--sysroot={}", sysroot));
    }
    for (const std::string& define : defines) {
        arguments.push_back(std::format("-D{}", define));
    }
    for (const std::string& directory : include_dirs) {
        arguments.push_back(std::format("-I{}", directory));
    }

    std::string declarations;
    std::string accessor_decls;
    std::string accessor_defs;
    std::vector<InterpWrapper> interp_wrappers;
    std::vector<std::string> limitations;
    const bool ok = clang::tooling::runToolOnCodeWithArgs(
        std::make_unique<Action>(
            declarations,
            accessor_decls,
            accessor_defs,
            interp_wrappers,
            module,
            header,
            strip_prefix,
            limitations
        ),
        code,
        arguments,
        "mosaic_import.c"
    );

    if (!ok) {
        error = std::format("clang could not parse {}", header);
        return std::nullopt;
    }
    if (declarations.empty()) {
        error = std::format("{} has no importable declarations", header);
        return std::nullopt;
    }

    return Generated{
        .module = std::format("module {};\n\n{}", module, declarations),
        .accessor_decls = std::move(accessor_decls),
        .accessor_defs = std::move(accessor_defs),
        .interp_wrappers = std::move(interp_wrappers),
        .limitations = std::move(limitations),
    };
}

}
