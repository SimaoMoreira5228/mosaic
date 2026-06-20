#include "translation.hpp"

#include <algorithm>
#include <cctype>
#include <format>
#include <string_view>

#include "names/names.hpp"
#include "clang/AST/Attr.h"
#include "clang/AST/Type.h"
#include "clang/Lex/MacroInfo.h"
#include "llvm/Support/Casting.h"

namespace mosaic::c_import {

namespace {

bool macro_candidate(std::string_view name) {
    if (name.empty()) {
        return false;
    }

    bool letter = false;
    for (const char character : name) {
        if (std::islower(static_cast<unsigned char>(character)) != 0) {
            return false;
        }
        if (std::isalpha(static_cast<unsigned char>(character)) != 0) {
            letter = true;
        }
    }
    return letter && identifier(name);
}

ConstantType enum_type(const llvm::APSInt& value) {
    if (value.isSigned()) {
        return value.isIntN(32) ? ConstantType::Int : ConstantType::LongLong;
    }
    return value.isIntN(32) ? ConstantType::UInt : ConstantType::ULongLong;
}

}

Translation::Translation(
    clang::ASTContext& context,
    const clang::Preprocessor& preprocessor,
    std::string& out,
    std::string& accessor_decls,
    std::string& accessor_defs,
    std::string_view header,
    std::string_view strip_prefix
) :
    context_(context), preprocessor_(preprocessor), out_(out), accessor_decls_(accessor_decls),
    accessor_defs_(accessor_defs), header_(header), strip_prefix_(strip_prefix) {
}

std::string_view Translation::mapped_name(std::string_view name) const {
    if (!strip_prefix_.empty() && name.size() > strip_prefix_.size() &&
        name.starts_with(strip_prefix_)) {
        return name.substr(strip_prefix_.size());
    }
    return name;
}

void Translation::run() {
    collect(context_.getTranslationUnitDecl());
    register_macros();
    assign_names();
    emit();
}

void Translation::collect(clang::DeclContext* context) {
    for (clang::Decl* decl : context->decls()) {
        if (decl->isImplicit()) {
            continue;
        }

        if (auto* record = llvm::dyn_cast<clang::RecordDecl>(decl)) {
            register_record(record);
            collect(record);
            continue;
        }
        if (auto* enumeration = llvm::dyn_cast<clang::EnumDecl>(decl)) {
            register_enum(enumeration);
            continue;
        }
        if (auto* alias = llvm::dyn_cast<clang::TypedefNameDecl>(decl)) {
            register_alias(alias);
            continue;
        }
        if (auto* function = llvm::dyn_cast<clang::FunctionDecl>(decl)) {
            register_function(function);
            continue;
        }
        if (auto* variable = llvm::dyn_cast<clang::VarDecl>(decl)) {
            register_variable(variable);
            continue;
        }
        if (auto* linkage = llvm::dyn_cast<clang::LinkageSpecDecl>(decl)) {
            collect(linkage);
            continue;
        }
        if (auto* space = llvm::dyn_cast<clang::NamespaceDecl>(decl)) {
            collect(space);
        }
    }
}

void Translation::register_record(const clang::RecordDecl* decl, std::string preferred) {
    const auto* canonical = llvm::cast<clang::RecordDecl>(decl->getCanonicalDecl());
    if (preferred.empty()) {
        preferred = decl->getNameAsString();
    }
    if (preferred.empty()) {
        if (const clang::TypedefNameDecl* named = decl->getTypedefNameForAnonDecl()) {
            preferred = named->getNameAsString();
        }
    }

    const auto [found, inserted] = record_index_.try_emplace(canonical, records_.size());
    if (inserted) {
        records_.push_back(
            RecordEntry{.decl = decl, .preferred = std::move(preferred), .name = {}, .emit = false}
        );
        return;
    }

    RecordEntry& entry = records_[found->second];
    if (decl->isCompleteDefinition() && !entry.decl->isCompleteDefinition()) {
        entry.decl = decl;
    }
    if (entry.preferred.empty()) {
        entry.preferred = std::move(preferred);
    }
}

void Translation::register_enum(const clang::EnumDecl* decl) {
    for (const clang::EnumConstantDecl* item : decl->enumerators()) {
        const std::string name = item->getNameAsString();
        if (name.empty() || constant_index_.contains(name)) {
            continue;
        }

        const llvm::APSInt& value = item->getInitVal();
        ConstantEntry entry;
        entry.name = name;
        entry.bits = value.isSigned() ? static_cast<std::uint64_t>(value.getSExtValue())
                                      : value.getZExtValue();
        entry.type = enum_type(value);

        constant_index_.emplace(name, constants_.size());
        constants_.push_back(std::move(entry));
    }
}

void Translation::register_alias(const clang::TypedefNameDecl* decl) {
    if (alias_index_.try_emplace(decl, aliases_.size()).second) {
        aliases_.push_back(AliasEntry{.decl = decl, .name = {}, .emit = false});
    }

    const clang::QualType underlying = decl->getUnderlyingType();
    if (const auto* record = underlying->getAs<clang::RecordType>()) {
        register_record(record->getDecl(), decl->getNameAsString());
        collect(record->getDecl());
    }
}

void Translation::register_function(const clang::FunctionDecl* decl) {
    const std::string name = decl->getNameAsString();
    if (name.empty() || name == "main" || name.starts_with("_") || listed(name) ||
        !identifier(name)) {
        return;
    }
    functions_.push_back(decl);
}

void Translation::register_variable(const clang::VarDecl* decl) {
    const std::string name = decl->getNameAsString();
    if (name.empty() || name.starts_with("_") || listed(name) || !identifier(name) ||
        decl->isLocalVarDecl() || decl->getType().isNull()) {
        return;
    }

    variables_.push_back(decl);
}

void Translation::register_macros() {
    for (const auto& [identifier_info, state] : preprocessor_.macros()) {
        const clang::MacroDirective* directive = state.getLatest();
        if (directive == nullptr) {
            continue;
        }

        const clang::MacroInfo* info = directive->getMacroInfo();
        if (info == nullptr) {
            continue;
        }

        const std::string name = identifier_info->getName().str();
        if (!macro_candidate(name)) {
            continue;
        }
        if (info->isObjectLike()) {
            macros_.push_back(
                MacroEntry{.name = name, .output_name = {}, .info = info, .text = {}}
            );
        } else if (info->isFunctionLike() && !name.starts_with('_')) {
            function_macros_.push_back(
                FunctionMacroEntry{
                    .name = name,
                    .output_name = {},
                    .info = info,
                    .params = {},
                    .expression = {},
                }
            );
        }
    }
}

void Translation::assign_names() {
    used_.clear();
    assign_functions();
    assign_constants();
    assign_records();
    assign_aliases();
    assign_variables();
    assign_macros();
    assign_function_macros();
}

void Translation::assign_functions() {
    std::vector<const clang::FunctionDecl*> accepted;
    std::unordered_set<std::string> names;

    for (const clang::FunctionDecl* function : functions_) {
        const std::string name(mapped_name(function->getNameAsString()));
        if (!names.insert(name).second || !used_.insert(name).second) {
            continue;
        }
        function_names_[function] = name;
        accepted.push_back(function);
    }
    functions_ = std::move(accepted);
}

void Translation::assign_variables() {
    std::vector<const clang::VarDecl*> accepted;
    std::unordered_set<std::string> names;

    for (const clang::VarDecl* variable : variables_) {
        std::string type;
        if (!map_global(variable->getType(), type)) {
            continue;
        }

        const std::string name(mapped_name(variable->getNameAsString()));
        if (!names.insert(name).second || !used_.insert(name).second) {
            continue;
        }
        variable_names_[variable] = name;
        accepted.push_back(variable);
    }
    variables_ = std::move(accepted);
}

void Translation::assign_constants() {
    for (ConstantEntry& entry : constants_) {
        const std::string name(mapped_name(entry.name));
        if (!listed(entry.name) && used_.insert(name).second) {
            entry.output_name = name;
            entry.emit = true;
        }
    }
}

void Translation::assign_records() {
    for (RecordEntry& record : records_) {
        if (record.preferred.empty()) {
            continue;
        }

        const std::string base = sanitized(mapped_name(record.preferred));
        std::string name = base;
        std::size_t suffix = 0;
        while (!used_.insert(name).second) {
            ++suffix;
            name = suffix == 1 ? base + "_t" : std::format("{}_t{}", base, suffix);
        }

        record.name = std::move(name);
        record.emit = true;
    }
}

void Translation::assign_aliases() {
    for (AliasEntry& alias : aliases_) {
        std::string name = sanitized(mapped_name(alias.decl->getNameAsString()));
        if (!used_.insert(name).second) {
            continue;
        }

        std::string target;
        if (!map_type(alias.decl->getUnderlyingType(), target) || target == name) {
            used_.erase(name);
            continue;
        }

        alias.name = std::move(name);
        alias.emit = true;
    }
}

}
