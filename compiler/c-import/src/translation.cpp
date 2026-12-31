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

const clang::FunctionProtoType* direct_callback_type(clang::QualType type) {
    const clang::QualType canonical = type.getCanonicalType();
    const clang::Type* raw = canonical.getTypePtr();
    if (raw == nullptr) {
        return nullptr;
    }
    const auto* pointer = raw->getAs<clang::PointerType>();
    if (pointer == nullptr) {
        return nullptr;
    }
    const clang::QualType pointee = pointer->getPointeeType();
    if (pointee.isNull()) {
        return nullptr;
    }
    return pointee.getTypePtr()->getAs<clang::FunctionProtoType>();
}

}

Translation::Translation(
    clang::ASTContext& context,
    const clang::Preprocessor& preprocessor,
    std::string& out,
    std::string& accessor_decls,
    std::string& accessor_defs,
    std::vector<InterpWrapper>& interp_wrappers,
    std::string_view module,
    std::string_view header,
    std::string_view strip_prefix
) :
    context_(context), preprocessor_(preprocessor), out_(out), accessor_decls_(accessor_decls),
    accessor_defs_(accessor_defs), interp_wrappers_(interp_wrappers), module_(module),
    header_(header), strip_prefix_(strip_prefix) {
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
    std::string enum_name = decl->getNameAsString();
    if (enum_name.empty()) {
        if (const clang::TypedefNameDecl* named = decl->getTypedefNameForAnonDecl()) {
            enum_name = named->getNameAsString();
        }
    }
    std::string metadata;
    if (!enum_name.empty()) {
        const clang::QualType underlying = decl->getIntegerType();
        const std::uint64_t size = underlying.isNull() ? 4 : context_.getTypeSize(underlying) / 8;
        const bool is_signed = !underlying.isNull() && underlying->isSignedIntegerType();
        std::string descriptor = std::format(
            "@c.enumeration(\"{}\", {}, {}",
            sanitized(mapped_name(enum_name)),
            size,
            is_signed ? 1 : 0
        );
        for (const clang::EnumConstantDecl* constant : decl->enumerators()) {
            const llvm::APSInt& value = constant->getInitVal();
            const std::int64_t number = value.isSigned()
                ? value.getSExtValue()
                : static_cast<std::int64_t>(value.getZExtValue());
            descriptor += std::format(
                ", \"{}\", {}",
                sanitized(mapped_name(constant->getNameAsString())),
                number
            );
        }
        descriptor += ")\n";
        metadata = std::move(descriptor);
    }

    for (const clang::EnumConstantDecl* item : decl->enumerators()) {
        const std::string name = item->getNameAsString();
        if (name.empty() || constant_index_.contains(name)) {
            continue;
        }

        const llvm::APSInt& value = item->getInitVal();
        ConstantEntry entry;
        entry.name = name;
        entry.metadata = metadata;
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
    std::ranges::sort(macros_, [](const MacroEntry& left, const MacroEntry& right) {
        return left.name < right.name;
    });
    std::ranges::sort(
        function_macros_,
        [](const FunctionMacroEntry& left, const FunctionMacroEntry& right) {
            return left.name < right.name;
        }
    );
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

bool Translation::has_function_type(clang::QualType type, int depth) const {
    if (type.isNull() || depth > 8) {
        return true;
    }
    const clang::QualType canonical = type.getCanonicalType();
    const clang::Type* raw = canonical.getTypePtr();
    if (raw == nullptr) {
        return true;
    }
    if (llvm::isa<clang::FunctionProtoType>(raw) || llvm::isa<clang::FunctionNoProtoType>(raw)) {
        return true;
    }
    if (const auto* pointer = raw->getAs<clang::PointerType>()) {
        return has_function_type(pointer->getPointeeType(), depth + 1);
    }
    if (const auto* adjusted = raw->getAs<clang::AdjustedType>()) {
        return has_function_type(adjusted->getAdjustedType(), depth + 1);
    }
    if (const auto* array = raw->getAsArrayTypeUnsafe()) {
        return has_function_type(array->getElementType(), depth + 1);
    }
    return false;
}

std::string Translation::c_type(clang::QualType type) const {
    std::string written = type.getAsString(context_.getPrintingPolicy());
    const std::string canonical = type.getCanonicalType().getAsString(context_.getPrintingPolicy());
    if (canonical.find("(unnamed") != std::string::npos ||
        canonical.find("(anonymous") != std::string::npos) {
        return written;
    }
    return canonical;
}

std::string Translation::wrapper_symbol(std::string_view name) const {
    return std::format("__mosaic_ci_{}_{}", sanitized(module_), name);
}

bool Translation::interp_wrapper_supported(const clang::FunctionDecl* decl) const {
    if (decl->isVariadic()) {
        return false;
    }
    const clang::Type* type = decl->getType().getTypePtr();
    if (type == nullptr || llvm::dyn_cast<clang::FunctionProtoType>(type) == nullptr) {
        return false;
    }
    if (has_function_type(decl->getReturnType(), 0)) {
        return false;
    }
    for (const clang::ParmVarDecl* param : decl->parameters()) {
        if (const clang::FunctionProtoType* callback = direct_callback_type(param->getType())) {
            if (callback->isVariadic() || has_function_type(callback->getReturnType(), 0)) {
                return false;
            }
            for (const clang::QualType nested : callback->getParamTypes()) {
                if (has_function_type(nested, 0)) {
                    return false;
                }
            }
            continue;
        }
        if (has_function_type(param->getType(), 0)) {
            return false;
        }
    }
    return true;
}

void Translation::emit_interp_function(
    const clang::FunctionDecl* function,
    std::string_view name,
    std::string_view symbol
) {
    static_cast<void>(symbol);
    if (!interp_wrapper_supported(function)) {
        return;
    }

    const std::string wrapper = wrapper_symbol(function->getNameAsString());
    const std::string exported = wrapper + "__invoke";
    const std::size_t param_count = function->getNumParams();
    constexpr std::size_t trampoline_slots = 64;
    std::vector<std::string> param_types(param_count);
    std::vector<std::string> callback_getters(param_count);
    std::string code;

    for (std::size_t i = 0; i < param_count; ++i) {
        const clang::QualType param = function->getParamDecl(static_cast<unsigned>(i))->getType();
        const clang::FunctionProtoType* callback = direct_callback_type(param);
        if (callback == nullptr) {
            continue;
        }

        const std::string base = wrapper + "_cb_" + std::to_string(i);
        const std::string cb_type = base + "_type";
        const std::string result =
            callback->getReturnType()->isVoidType() ? "void" : c_type(callback->getReturnType());
        std::vector<std::string> param_list;
        for (const clang::QualType nested : callback->getParamTypes()) {
            param_list.push_back(c_type(nested));
        }

        code += "typedef " + result + " (*" + cb_type + ")(";
        if (param_list.empty()) {
            code += "void";
        } else {
            for (std::size_t j = 0; j < param_list.size(); ++j) {
                if (j > 0) {
                    code += ", ";
                }
                code += param_list[j];
            }
        }
        code += ");\n";
        code += "static uint64_t " + base + "_keys[" + std::to_string(trampoline_slots) + "];\n";

        for (std::size_t slot = 0; slot < trampoline_slots; ++slot) {
            code += "static " + result + " " + base + "_slot_" + std::to_string(slot) + "(";
            if (param_list.empty()) {
                code += "void";
            } else {
                for (std::size_t j = 0; j < param_list.size(); ++j) {
                    if (j > 0) {
                        code += ", ";
                    }
                    code += param_list[j] + " p" + std::to_string(j);
                }
            }
            code += ") {\n";
            code += "    uint64_t slots[" +
                std::to_string(std::max<std::size_t>(param_list.size(), 1)) + "] = {0};\n";
            for (std::size_t j = 0; j < param_list.size(); ++j) {
                code += "    memcpy(&slots[" + std::to_string(j) + "], &p" + std::to_string(j) +
                    ", sizeof p" + std::to_string(j) + ");\n";
            }
            code += "    uint8_t out[8] = {0};\n";
            code += "    (void)out;\n";
            code += "    mo_callback_dispatch(mo_callback_host, " + base + "_keys[" +
                std::to_string(slot) + "], out, (const uint8_t*)slots);\n";
            if (result != "void") {
                code += "    " + result + " value;\n";
                code += "    memcpy(&value, out, sizeof value);\n";
                code += "    return value;\n";
            }
            code += "}\n";
        }

        code += "static const " + cb_type + " " + base + "_table[" +
            std::to_string(trampoline_slots) + "] = {";
        for (std::size_t slot = 0; slot < trampoline_slots; ++slot) {
            if (slot > 0) {
                code += ", ";
            }
            code += base + "_slot_" + std::to_string(slot);
        }
        code += "};\n";
        code += "static " + cb_type + " " + base + "_get(uint64_t callback) {\n";
        code += "    if (callback == 0) {\n        return 0;\n    }\n";
        code += "    for (uint32_t i = 0; i < " + std::to_string(trampoline_slots) + "; ++i) {\n";
        code += "        if (" + base + "_keys[i] == callback) {\n            return " + base +
            "_table[i];\n        }\n    }\n";
        code += "    for (uint32_t i = 0; i < " + std::to_string(trampoline_slots) + "; ++i) {\n";
        code += "        if (" + base + "_keys[i] == 0) {\n            " + base +
            "_keys[i] = callback;\n            return " + base + "_table[i];\n        }\n    }\n";
        code += "    return 0;\n}\n";

        param_types[i] = cb_type;
        callback_getters[i] = base + "_get";
    }

    code +=
        std::format("MO_FOREIGN_EXPORT void {}(uint8_t* out, const uint8_t* in) {{\n", exported);
    if (param_count == 0) {
        code += "    (void)in;\n";
    }

    for (std::size_t i = 0; i < param_count; ++i) {
        const clang::QualType param = function->getParamDecl(static_cast<unsigned>(i))->getType();
        if (!callback_getters[i].empty()) {
            code += std::format("    {} a{};\n", param_types[i], i);
            code += std::format("    uint64_t cb{};\n", i);
            code += std::format("    memcpy(&cb{}, in + {}, sizeof cb{});\n", i, i * 8, i);
            code += std::format("    a{} = {}(cb{});\n", i, callback_getters[i], i);
            continue;
        }
        const std::string type = c_type(param);
        code += std::format("    {} a{};\n", type, i);
        code += std::format("    memcpy(&a{}, in + {}, sizeof a{});\n", i, i * 8, i);
    }

    std::string arguments;
    for (std::size_t i = 0; i < param_count; ++i) {
        if (i > 0) {
            arguments += ", ";
        }
        arguments += std::format("a{}", i);
    }

    const clang::QualType result = function->getReturnType();
    if (result->isVoidType()) {
        code += "    (void)out;\n";
        code += std::format("    {}({});\n", function->getNameAsString(), arguments);
    } else {
        code += std::format("    {} result;\n", c_type(result));
        code += std::format("    result = {}({});\n", function->getNameAsString(), arguments);
        code += "    memcpy(out, &result, sizeof result);\n";
    }
    code += "}\n";

    interp_wrappers_.push_back(
        InterpWrapper{
            .module = module_,
            .name = std::string(name),
            .symbol = exported,
            .code = std::move(code),
        }
    );
}

void Translation::emit_interp_variable(const clang::VarDecl* variable, std::string_view name) {
    const std::string wrapper = wrapper_symbol(variable->getNameAsString());
    const std::string exported = wrapper + "__invoke";
    const std::string code = std::format(
        "MO_FOREIGN_EXPORT void {}(uint8_t* out, const uint8_t* in) {{\n"
        "    (void)in;\n"
        "    uint64_t value = (uint64_t)(uintptr_t)&{};\n"
        "    memcpy(out, &value, sizeof value);\n"
        "}}\n",
        exported,
        variable->getNameAsString()
    );
    interp_wrappers_.push_back(
        InterpWrapper{
            .module = module_,
            .name = std::string(name),
            .symbol = exported,
            .code = code,
        }
    );
}

}
