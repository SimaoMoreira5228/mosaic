#include "macro_expression.hpp"

#include <cstdint>
#include <limits>
#include <string>
#include <unordered_map>

#include "names.hpp"
#include "translation.hpp"

namespace mosaic::c_import {

void Translation::assign_macros() {
    std::unordered_map<std::string, std::uint64_t> known;
    for (const ConstantEntry& entry : constants_) {
        if (entry.emit) {
            known.emplace(entry.name, entry.bits);
        }
    }

    std::unordered_map<std::string, ConstantType> types{
        {"char", ConstantType::Int},
        {"short", ConstantType::Int},
        {"int", ConstantType::Int},
        {"long", ConstantType::Long},
        {"bool", ConstantType::Int},
        {"i8", ConstantType::Int},
        {"i16", ConstantType::Int},
        {"i32", ConstantType::Int},
        {"i64", ConstantType::LongLong},
        {"isize", ConstantType::Long},
        {"u8", ConstantType::Int},
        {"u16", ConstantType::Int},
        {"u32", ConstantType::UInt},
        {"u64", ConstantType::ULongLong},
        {"usize", ConstantType::ULong},
        {"c_char", ConstantType::Int},
        {"c_short", ConstantType::Int},
        {"c_int", ConstantType::Int},
        {"c_uint", ConstantType::UInt},
        {"c_long", ConstantType::Long},
        {"c_ulong", ConstantType::ULong},
        {"c_longlong", ConstantType::LongLong},
        {"c_ulonglong", ConstantType::ULongLong},
        {"c_size", ConstantType::ULong},
    };

    for (const AliasEntry& alias : aliases_) {
        std::string mapped;
        if (!map_type(alias.decl->getUnderlyingType(), mapped)) {
            continue;
        }
        const auto found = types.find(mapped);
        if (found != types.end()) {
            types.emplace(alias.decl->getNameAsString(), found->second);
        }
    }

    bool progress = true;
    while (progress) {
        progress = false;

        for (MacroEntry& macro : macros_) {
            if (macro.resolved) {
                continue;
            }

            std::uint64_t value = 0;
            ConstantType type = ConstantType::Int;
            if (!evaluate_constant(macro.info, preprocessor_, known, types, value, type)) {
                continue;
            }

            macro.resolved = true;
            if (listed(macro.name) || !identifier(macro.name) || !used_.insert(macro.name).second) {
                continue;
            }

            macro.bits = value;
            macro.type = type;
            macro.emit = true;
            known.emplace(macro.name, value);
            progress = true;
        }
    }
}

void Translation::emit_macros() {
    bool emitted = false;

    for (const MacroEntry& macro : macros_) {
        if (!macro.emit) {
            continue;
        }

        ConstantType type = macro.type;
        if (type == ConstantType::Int &&
            macro.bits > static_cast<std::uint64_t>(std::numeric_limits<std::int32_t>::max())) {
            type = ConstantType::LongLong;
        }

        out_ += "pub const ";
        out_ += macro.name;
        out_ += ": ";
        out_ += constant_type_name(type);
        out_ += " = ";
        out_ += constant_value(macro.bits, type);
        out_ += ";\n";
        emitted = true;
    }

    if (emitted) {
        out_ += '\n';
    }
}

}
