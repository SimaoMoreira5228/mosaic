#include <cstdint>
#include <format>
#include <string>
#include <unordered_set>
#include <vector>

#include "translation.hpp"
#include "clang/AST/RecordLayout.h"

namespace mosaic::c_import {

namespace {

std::string parameter_qualifiers(clang::QualType type) {
    std::string qualifiers;
    const auto append = [&](std::string_view part) {
        if (!qualifiers.empty()) {
            qualifiers += " ";
        }
        qualifiers += part;
    };
    if (type.isConstQualified()) {
        append("const");
    }
    if (type.isVolatileQualified()) {
        append("volatile");
    }
    if (type.isRestrictQualified()) {
        append("restrict");
    }
    if (const auto* pointer = type->getAs<clang::PointerType>()) {
        const clang::QualType pointee = pointer->getPointeeType();
        if (pointee.isConstQualified()) {
            append("pointee-const");
        }
        if (pointee.isVolatileQualified()) {
            append("pointee-volatile");
        }
        if (pointee.isRestrictQualified()) {
            append("pointee-restrict");
        }
    }
    return qualifiers;
}

}

std::string_view Translation::constant_type_name(ConstantType type) {
    switch (type) {
    case ConstantType::Int:
        return "c_int";
    case ConstantType::UInt:
        return "c_uint";
    case ConstantType::Long:
        return "c_long";
    case ConstantType::ULong:
        return "c_ulong";
    case ConstantType::LongLong:
        return "c_longlong";
    case ConstantType::ULongLong:
        return "c_ulonglong";
    }
    return "c_int";
}

std::string Translation::constant_value(std::uint64_t bits, ConstantType type) {
    if (type == ConstantType::UInt) {
        return std::format("{}", bits & 0xFFFFFFFFULL);
    }
    if (type == ConstantType::ULong) {
        const std::uint64_t mask = sizeof(unsigned long) >= 8 ? ~0ULL : 0xFFFFFFFFULL;
        return std::format("{}", bits & mask);
    }
    if (type == ConstantType::ULongLong) {
        return std::format("{}", bits);
    }
    return std::format("{}", static_cast<std::int64_t>(bits));
}

void Translation::emit() {
    emit_records();
    emit_aliases();
    emit_constants();
    emit_functions();
    emit_variables();
    emit_macros();
    emit_function_macros();
}

void Translation::emit_records() {
    for (const RecordEntry& record : records_) {
        if (!record.emit) {
            continue;
        }

        std::vector<std::pair<std::string, std::string>> fields;
        if (record_emittable(record.decl)) {
            std::unordered_set<std::string> names;
            bool complete = true;

            for (const clang::FieldDecl* field : record.decl->fields()) {
                std::string name = field_name(field);
                if (name.empty()) {
                    complete = false;
                    break;
                }

                std::size_t suffix = 0;
                std::string unique = name;
                while (!names.insert(unique).second) {
                    ++suffix;
                    unique = suffix == 1 ? name + "_" : std::format("{}_{}", name, suffix);
                }

                std::string type;
                if (!map_type(field->getType(), type)) {
                    complete = false;
                    break;
                }
                fields.emplace_back(std::move(unique), std::move(type));
            }

            if (!complete) {
                fields.clear();
            }
        }

        if (record.decl->isCompleteDefinition()) {
            const clang::ASTRecordLayout& layout = context_.getASTRecordLayout(record.decl);
            out_ += std::format(
                "@c.layout({}, {})\n",
                layout.getSize().getQuantity(),
                layout.getAlignment().getQuantity()
            );
        }
        if (!fields.empty() && record.decl->isUnion()) {
            out_ += "@repr(union)\n";
        } else if (!fields.empty()) {
            out_ += "@repr(C)\n";
        }
        out_ += "pub struct ";
        out_ += record.name;
        out_ += " {";
        if (fields.empty()) {
            out_ += "}\n\n";

            BitfieldRecord bitfields;
            if (bitfield_record(record.decl, bitfields)) {
                emit_bitfields(record, bitfields);
            }
            continue;
        }

        out_ += '\n';
        std::size_t field_index = 0;
        for (const clang::FieldDecl* field : record.decl->fields()) {
            if (field_index >= fields.size()) {
                break;
            }
            const clang::QualType field_type = field->getType();
            std::string qualifiers;
            if (field_type.isConstQualified()) {
                qualifiers += "const";
            }
            if (field_type.isVolatileQualified()) {
                if (!qualifiers.empty()) {
                    qualifiers += " ";
                }
                qualifiers += "volatile";
            }
            if (field_type.isRestrictQualified()) {
                if (!qualifiers.empty()) {
                    qualifiers += " ";
                }
                qualifiers += "restrict";
            }
            if (!qualifiers.empty()) {
                out_ += "    @c.qualifier(\"";
                out_ += qualifiers;
                out_ += "\")\n";
            }
            out_ += "    pub ";
            out_ += fields[field_index].first;
            out_ += ": ";
            out_ += fields[field_index].second;
            out_ += ";\n";
            ++field_index;
        }
        out_ += "}\n\n";
    }
}

void Translation::emit_aliases() {
    for (const AliasEntry& alias : aliases_) {
        if (!alias.emit) {
            continue;
        }

        std::string target;
        if (!map_type(alias.decl->getUnderlyingType(), target)) {
            continue;
        }

        out_ += "pub type ";
        out_ += alias.name;
        out_ += " = ";
        out_ += target;
        out_ += ";\n\n";
    }
}

void Translation::emit_constants() {
    for (const ConstantEntry& entry : constants_) {
        if (!entry.emit) {
            continue;
        }

        if (!entry.metadata.empty()) {
            out_ += entry.metadata;
        }
        out_ += "pub const ";
        out_ += entry.output_name;
        out_ += ": ";
        out_ += constant_type_name(entry.type);
        out_ += " = ";
        out_ += constant_value(entry.bits, entry.type);
        out_ += ";\n";
    }
    if (!constants_.empty()) {
        out_ += '\n';
    }
}

void Translation::emit_functions() {
    for (const clang::FunctionDecl* function : functions_) {
        if (!function_supported(function)) {
            continue;
        }

        const auto named = function_names_.find(function);
        const std::string_view symbol = named != function_names_.end()
            ? std::string_view(named->second)
            : std::string_view(function->getNameAsString());
        if (symbol != function->getNameAsString()) {
            out_ += "@c_symbol(\"";
            out_ += function->getNameAsString();
            out_ += "\")\n";
        }

        for (unsigned i = 0; i < function->getNumParams(); ++i) {
            const clang::QualType param_type = function->getParamDecl(i)->getType();
            const std::string qualifiers = parameter_qualifiers(param_type);
            if (!qualifiers.empty()) {
                out_ += std::format("@c.param_qualifier({}, \"{}\")\n", i, qualifiers);
            }
        }
        if (function->isVariadic()) {
            out_ += "@c_variadic\npub unsafe fn ";
        } else {
            out_ += "pub fn ";
        }
        out_ += symbol;
        out_ += '(';

        for (unsigned i = 0; i < function->getNumParams(); ++i) {
            if (i > 0) {
                out_ += ", ";
            }

            std::string type;
            static_cast<void>(map_type(function->getParamDecl(i)->getType(), type));
            out_ += std::format("a{}: {}", i, type);
        }
        out_ += ')';

        std::string result;
        if (map_type(function->getReturnType(), result) && result != "void") {
            out_ += " -> ";
            out_ += result;
        }
        out_ += ";\n";
        emit_interp_function(function, symbol, function->getNameAsString());
    }
    if (!functions_.empty()) {
        out_ += '\n';
    }
}

void Translation::emit_variables() {
    for (const clang::VarDecl* variable : variables_) {
        std::string type;
        if (!map_global(variable->getType(), type)) {
            continue;
        }

        const auto named = variable_names_.find(variable);
        const std::string_view symbol = named != variable_names_.end()
            ? std::string_view(named->second)
            : std::string_view(variable->getNameAsString());
        if (symbol != variable->getNameAsString()) {
            out_ += "@c_symbol(\"";
            out_ += variable->getNameAsString();
            out_ += "\")\n";
        }

        out_ += "@c_global\npub fn ";
        out_ += symbol;
        out_ += "() -> raw<";
        out_ += type;
        out_ += ">;\n";
        emit_interp_variable(variable, symbol);
    }
    if (!variables_.empty()) {
        out_ += '\n';
    }
}

}
