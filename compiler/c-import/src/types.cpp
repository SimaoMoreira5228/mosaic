#include <cctype>
#include <format>
#include <string>
#include <string_view>
#include <vector>

#include "names.hpp"
#include "translation.hpp"
#include "clang/AST/Attr.h"
#include "clang/AST/Type.h"
#include "llvm/Support/Casting.h"

namespace mosaic::c_import {

namespace {

bool builtin_name(const clang::BuiltinType* builtin, std::string& out) {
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

void join_params(const std::vector<std::string>& params, std::string& out) {
    out = "Fn(";
    for (std::size_t i = 0; i < params.size(); ++i) {
        if (i > 0) {
            out += ", ";
        }
        out += params[i];
    }
    out += ')';
}

}

bool Translation::map_function_type(const clang::FunctionProtoType* type, std::string& out) const {
    if (type->isVariadic()) {
        return false;
    }

    std::vector<std::string> params;
    params.reserve(type->getParamTypes().size());

    for (const clang::QualType param : type->getParamTypes()) {
        std::string text;
        if (!map_type(param, text)) {
            return false;
        }
        params.push_back(std::move(text));
    }

    std::string result;
    if (!map_type(type->getReturnType(), result)) {
        return false;
    }

    join_params(params, out);
    if (result != "void") {
        out += " -> ";
        out += result;
    }
    return true;
}

bool Translation::map_type(clang::QualType type, std::string& out) const {
    if (type.isNull()) {
        return false;
    }

    type = type.getUnqualifiedType();
    const clang::Type* raw = type.getTypePtr();
    if (raw == nullptr) {
        return false;
    }

    if (const auto* alias = llvm::dyn_cast<clang::TypedefType>(raw)) {
        const auto found = alias_index_.find(alias->getDecl());
        if (found != alias_index_.end()) {
            const AliasEntry& entry = aliases_[found->second];
            if (entry.emit) {
                out = entry.name;
                return true;
            }
        }
    }
    if (const auto* attributed = llvm::dyn_cast<clang::AttributedType>(raw)) {
        return map_type(attributed->getModifiedType(), out);
    }

    if (raw->isVoidType()) {
        out = "void";
        return true;
    }
    if (raw->isBooleanType()) {
        out = "bool";
        return true;
    }
    if (raw->isAnyComplexType() || raw->isVectorType() || raw->isAtomicType()) {
        return false;
    }

    if (const auto* record = raw->getAs<clang::RecordType>()) {
        if (!record_emittable(record->getDecl())) {
            return false;
        }
        out = record_name(record->getDecl());
        return !out.empty();
    }
    if (raw->getAs<clang::EnumType>() != nullptr) {
        out = "c_int";
        return true;
    }

    if (const auto* pointer = raw->getAs<clang::PointerType>()) {
        const clang::QualType pointee = pointer->getPointeeType();
        if (pointee->isVoidType()) {
            out = "raw<void>";
            return true;
        }
        if (const auto* function = pointee->getAs<clang::FunctionProtoType>()) {
            return map_function_type(function, out);
        }
        if (pointee->getAs<clang::FunctionNoProtoType>() != nullptr) {
            return false;
        }
        if (const auto* record = pointee->getAs<clang::RecordType>()) {
            const std::string name = record_name(record->getDecl());
            if (name.empty()) {
                return false;
            }
            out = std::format("raw<{}>", name);
            return true;
        }

        std::string inner;
        if (!map_type(pointee, inner)) {
            return false;
        }
        out = std::format("raw<{}>", inner);
        return true;
    }

    if (const auto* function = raw->getAs<clang::FunctionProtoType>()) {
        return map_function_type(function, out);
    }
    if (const auto* array = llvm::dyn_cast<clang::ConstantArrayType>(raw)) {
        std::string inner;
        if (!map_type(array->getElementType(), inner)) {
            return false;
        }

        const llvm::APInt& size = array->getSize();
        if (size.isZero() || !size.isIntN(31)) {
            return false;
        }
        out = std::format("{}[{}]", inner, size.getZExtValue());
        return true;
    }

    const auto* builtin = raw->getAs<clang::BuiltinType>();
    if (builtin == nullptr) {
        return false;
    }
    return builtin_name(builtin, out);
}

bool Translation::map_global(clang::QualType type, std::string& out) const {
    type = type.getUnqualifiedType();
    const clang::Type* raw = type.getTypePtr();
    if (raw == nullptr) {
        return false;
    }

    if (const auto* record = raw->getAs<clang::RecordType>()) {
        out = record_name(record->getDecl());
        return !out.empty();
    }
    if (const auto* array = llvm::dyn_cast<clang::ConstantArrayType>(raw)) {
        std::string inner;
        if (!map_global(array->getElementType(), inner)) {
            return false;
        }

        const llvm::APInt& size = array->getSize();
        if (size.isZero() || !size.isIntN(31)) {
            return false;
        }
        out = std::format("{}[{}]", inner, size.getZExtValue());
        return true;
    }

    return map_type(type, out);
}

bool Translation::record_emittable(const clang::RecordDecl* decl) const {
    const auto* canonical = llvm::cast<clang::RecordDecl>(decl->getCanonicalDecl());

    if (const auto found = emittable_.find(canonical); found != emittable_.end()) {
        return found->second;
    }
    if (!checking_.insert(canonical).second) {
        return false;
    }

    bool ok = true;
    const auto index = record_index_.find(canonical);
    if (index == record_index_.end() || !records_[index->second].emit) {
        ok = false;
    } else {
        const clang::RecordDecl* definition = records_[index->second].decl;
        ok = definition->isCompleteDefinition() && !definition->isUnion() &&
            !definition->hasAttr<clang::PackedAttr>() && !definition->hasAttr<clang::AlignedAttr>();

        for (const clang::FieldDecl* field : definition->fields()) {
            if (!ok) {
                break;
            }
            if (field->isImplicit() || field->isBitField() || field->isAnonymousStructOrUnion()) {
                ok = false;
                break;
            }

            std::string text;
            ok = map_type(field->getType(), text);
        }
    }

    checking_.erase(canonical);
    emittable_.emplace(canonical, ok);
    return ok;
}

bool Translation::boundary_supported(clang::QualType type) const {
    type = type.getUnqualifiedType();
    const clang::Type* raw = type.getTypePtr();
    if (raw == nullptr) {
        return false;
    }

    if (const auto* alias = llvm::dyn_cast<clang::TypedefType>(raw)) {
        return boundary_supported(alias->getDecl()->getUnderlyingType());
    }
    if (const auto* attributed = llvm::dyn_cast<clang::AttributedType>(raw)) {
        return boundary_supported(attributed->getModifiedType());
    }

    if (raw->isVoidType() || raw->isBooleanType() || raw->getAs<clang::EnumType>() != nullptr) {
        return true;
    }
    if (raw->getAs<clang::BuiltinType>() != nullptr) {
        std::string text;
        return map_type(type, text);
    }
    if (raw->getAs<clang::RecordType>() != nullptr) {
        return false;
    }
    if (const auto* pointer = raw->getAs<clang::PointerType>()) {
        const clang::QualType pointee = pointer->getPointeeType();
        if (pointee->getAs<clang::FunctionProtoType>() != nullptr) {
            return boundary_supported(pointee);
        }
        return pointee->getAs<clang::FunctionNoProtoType>() == nullptr;
    }
    if (const auto* function = raw->getAs<clang::FunctionProtoType>()) {
        const clang::QualType result = function->getReturnType();
        if (function->isVariadic() || !boundary_supported(result) ||
            result->getAs<clang::PointerType>() != nullptr ||
            result->getAs<clang::RecordType>() != nullptr) {
            return false;
        }
        for (const clang::QualType param : function->getParamTypes()) {
            if (!boundary_supported(param) || param->getAs<clang::PointerType>() != nullptr ||
                param->getAs<clang::RecordType>() != nullptr) {
                return false;
            }
        }
        return true;
    }
    return false;
}

bool Translation::function_supported(const clang::FunctionDecl* decl) const {
    if (decl->isVariadic()) {
        return false;
    }

    std::string text;
    if (!boundary_supported(decl->getReturnType()) || !map_type(decl->getReturnType(), text)) {
        return false;
    }

    for (const clang::ParmVarDecl* param : decl->parameters()) {
        if (!boundary_supported(param->getType()) || !map_type(param->getType(), text)) {
            return false;
        }
    }
    return true;
}

std::string Translation::record_name(const clang::RecordDecl* decl) const {
    const auto found = record_index_.find(llvm::cast<clang::RecordDecl>(decl->getCanonicalDecl()));
    if (found == record_index_.end()) {
        return {};
    }

    const RecordEntry& entry = records_[found->second];
    return entry.emit ? entry.name : std::string{};
}

std::string Translation::field_name(const clang::FieldDecl* field) const {
    std::string name = field->getNameAsString();
    if (name.empty()) {
        return {};
    }

    const bool word = !name.empty() && std::isdigit(static_cast<unsigned char>(name.front())) == 0;
    bool plain = word;
    for (const char character : name) {
        const bool valid = (character >= '0' && character <= '9') ||
            (character >= 'a' && character <= 'z') || (character >= 'A' && character <= 'Z') ||
            character == '_';
        plain = plain && valid;
    }
    if (!plain) {
        return {};
    }

    if (keyword(name) || reserved(name)) {
        name += '_';
    }
    return name;
}

}
