#include <cstdint>
#include <format>
#include <string>
#include <string_view>
#include <vector>

#include "translation.hpp"
#include "clang/AST/Attr.h"
#include "clang/AST/RecordLayout.h"
#include "clang/AST/Type.h"
#include "clang/Basic/TargetInfo.h"
#include "llvm/Support/Casting.h"

namespace mosaic::c_import {

namespace {

std::uint64_t fnv1a(std::string_view text, std::uint64_t hash = 1469598103934665603ULL) {
    for (const char character : text) {
        hash ^= static_cast<std::uint64_t>(static_cast<unsigned char>(character));
        hash *= 1099511628211ULL;
    }
    return hash;
}

}

std::string Translation::c_record_type(const clang::RecordDecl* decl) const {
    if (const clang::TypedefNameDecl* named = decl->getTypedefNameForAnonDecl()) {
        return named->getNameAsString();
    }
    if (decl->getDeclName().isEmpty()) {
        return {};
    }

    switch (decl->getTagKind()) {
    case clang::TagTypeKind::Struct:
        return "struct " + decl->getNameAsString();
    default:
        return {};
    }
}

std::string Translation::bitfield_unique(std::string_view c_type, std::string_view field) const {
    std::string key(header_);
    key += '\n';
    key += c_type;
    key += '.';
    key += field;
    return std::format("{:016x}", fnv1a(key));
}

bool Translation::bitfield_record(const clang::RecordDecl* decl, BitfieldRecord& out) {
    const auto* canonical = llvm::cast<clang::RecordDecl>(decl->getCanonicalDecl());
    const auto index = record_index_.find(canonical);
    if (index == record_index_.end()) {
        return false;
    }

    const RecordEntry& record = records_[index->second];
    if (!record.emit) {
        return false;
    }

    const clang::RecordDecl* definition = record.decl;
    if (definition == nullptr || !definition->isCompleteDefinition() || !definition->isStruct()) {
        return false;
    }
    if (definition->hasAttr<clang::PackedAttr>() || definition->hasAttr<clang::AlignedAttr>()) {
        return false;
    }
    if (definition->isAnonymousStructOrUnion()) {
        return false;
    }

    const std::string c_type = c_record_type(definition);
    if (c_type.empty()) {
        return false;
    }

    bool has_bitfield = false;
    for (const clang::FieldDecl* field : definition->fields()) {
        if (!field->isBitField()) {
            continue;
        }
        has_bitfield = true;
        break;
    }
    if (!has_bitfield) {
        return false;
    }

    if (context_.getTargetInfo().isBigEndian()) {
        limitations_.push_back(
            std::format(
                "bitfields in `{}` are not exposed as accessors on a big-endian target",
                record.name
            )
        );
        return false;
    }

    const clang::ASTRecordLayout& layout = context_.getASTRecordLayout(definition);
    BitfieldRecord found{.decl = definition, .c_type = c_type, .fields = {}};

    for (const clang::FieldDecl* field : definition->fields()) {
        if (field->isImplicit() || field->isAnonymousStructOrUnion()) {
            return false;
        }
        if (!field->isBitField()) {
            continue;
        }

        const clang::QualType type = field->getType();
        if (type->isEnumeralType() || !type->isIntegerType()) {
            return false;
        }

        const std::uint64_t width = field->getBitWidthValue();
        if (width == 0 || width > 64) {
            return false;
        }

        if (field->getName().empty()) {
            continue;
        }

        std::string mosaic_type;
        if (!map_type(type, mosaic_type)) {
            return false;
        }

        const std::string name = field_name(field);
        if (name.empty()) {
            return false;
        }

        found.fields.push_back(
            BitfieldField{
                .field = field,
                .offset = static_cast<std::uint32_t>(layout.getFieldOffset(field->getFieldIndex())),
                .width = static_cast<std::uint32_t>(width),
                .is_signed = !type->isUnsignedIntegerType(),
                .name = name,
                .type = std::move(mosaic_type),
                .unique = bitfield_unique(c_type, field->getNameAsString()),
            }
        );
    }

    if (found.fields.empty()) {
        return false;
    }
    out = std::move(found);
    return true;
}

void Translation::emit_bitfields(const RecordEntry& record, const BitfieldRecord& bitfields) {
    for (const BitfieldField& field : bitfields.fields) {
        out_ += std::format(
            "@bitfield({}, {}, {}, \"{}\")\n"
            "fn __mosaic_bf_get_{}(self_: raw<{}>) -> {};\n\n",
            field.offset,
            field.width,
            field.is_signed ? 1 : 0,
            field.name,
            field.unique,
            record.name,
            field.type
        );
        out_ += std::format(
            "@bitfield({}, {}, {}, \"{}\")\n"
            "fn __mosaic_bf_set_{}(self_: raw<{}>, value: {});\n\n",
            field.offset,
            field.width,
            field.is_signed ? 1 : 0,
            field.name,
            field.unique,
            record.name,
            field.type
        );
    }

    out_ += "extend ";
    out_ += record.name;
    out_ += " {\n";

    for (const BitfieldField& field : bitfields.fields) {
        out_ += std::format("    pub fn get_{}(&self) -> {} {{\n", field.name, field.type);
        out_ += std::format(
            "        return unsafe {{ __mosaic_bf_get_{}(self as raw<{}>) }};\n",
            field.unique,
            record.name
        );
        out_ += "    }\n\n";

        out_ += std::format(
            "    pub fn set_{}(&mut self, value: {}) {{\n"
            "        unsafe {{ __mosaic_bf_set_{}(self as raw<{}>, value); }}\n"
            "    }}\n\n",
            field.name,
            field.type,
            field.unique,
            record.name
        );
    }

    out_ += "}\n\n";

    for (const BitfieldField& field : bitfields.fields) {
        const std::string c_field = field.field->getNameAsString();
        const std::string c_value = field.field->getType().getCanonicalType().getAsString();

        accessor_decls_ += std::format(
            "{} __mosaic_bf_get_{}(const {}* self);\n"
            "void __mosaic_bf_set_{}({}* self, {} value);\n",
            c_value,
            field.unique,
            bitfields.c_type,
            field.unique,
            bitfields.c_type,
            c_value
        );
        accessor_defs_ += std::format(
            "{} __mosaic_bf_get_{}(const {}* self) {{\n"
            "    return self->{};\n"
            "}}\n",
            c_value,
            field.unique,
            bitfields.c_type,
            c_field
        );
        accessor_defs_ += std::format(
            "void __mosaic_bf_set_{}({}* self, {} value) {{\n"
            "    self->{} = ({})value;\n"
            "}}\n\n",
            field.unique,
            bitfields.c_type,
            c_value,
            c_field,
            c_value
        );
    }
}

}
