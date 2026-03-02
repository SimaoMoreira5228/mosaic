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
    Consumer(const clang::Preprocessor& preprocessor, std::string& out) :
        preprocessor_(preprocessor), out_(out) {
    }

    void HandleTranslationUnit(clang::ASTContext& context) override {
        Translation translation(context, preprocessor_, out_);
        translation.run();
    }

  private:
    const clang::Preprocessor& preprocessor_;
    std::string& out_;
};

class Action : public clang::ASTFrontendAction {
  public:
    explicit Action(std::string& out) : out_(out) {
    }

    std::unique_ptr<clang::ASTConsumer>
    CreateASTConsumer(clang::CompilerInstance& instance, llvm::StringRef) override {
        return std::make_unique<Consumer>(instance.getPreprocessor(), out_);
    }

  private:
    std::string& out_;
};

}

std::optional<std::string> generate(
    std::string_view header,
    std::string_view module,
    std::span<const std::string> include_dirs,
    std::span<const std::string> defines,
    std::string_view standard,
    std::string_view target,
    std::string_view sysroot,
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
#ifdef MOSAIC_CLANG_RESOURCE_DIR
    arguments.push_back(std::format("-resource-dir={}", MOSAIC_CLANG_RESOURCE_DIR));
#endif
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
        error = std::format("{} has no importable declarations", header);
        return std::nullopt;
    }

    return std::format("module {};\n\n{}", module, declarations);
}

}
