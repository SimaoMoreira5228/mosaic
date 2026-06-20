#include "macro/macro_expression.hpp"
#include "macro/macro_function.hpp"
#include "macro/macro_literals.hpp"

#include <cstdint>
#include <cstdio>
#include <format>
#include <limits>
#include <string>
#include <unordered_map>

#include "names/names.hpp"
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

            if (evaluate_constant(macro.info, preprocessor_, known, types, value, type)) {
                macro.kind = MacroKind::Integer;
                macro.bits = value;
                macro.type = type;
                known[macro.name] = value;
            } else {
                double number = 0.0;
                bool single = false;
                std::string text;

                if (evaluate_float(macro.info, preprocessor_, number, single)) {
                    macro.kind = single ? MacroKind::Float32 : MacroKind::Float64;
                    macro.number = number;
                } else if (evaluate_text(macro.info, preprocessor_, text)) {
                    macro.kind = MacroKind::Text;
                    macro.text = std::move(text);
                } else {
                    continue;
                }
            }

            macro.resolved = true;
            const std::string mapped(mapped_name(macro.name));
            if (listed(macro.name) || !identifier(macro.name) || !identifier(mapped) ||
                !used_.insert(mapped).second) {
                progress = true;
                continue;
            }

            macro.output_name = mapped;
            macro.emit = true;
            progress = true;
        }
    }
}

void Translation::assign_function_macros() {
    for (FunctionMacroEntry& macro : function_macros_) {
        FunctionMacro translated;
        if (!translate_function_macro(macro.info, preprocessor_, translated)) {
            continue;
        }

        const std::string mapped(mapped_name(macro.name));
        if (listed(macro.name) || !identifier(macro.name) || !identifier(mapped) ||
            !used_.insert(mapped).second) {
            continue;
        }

        macro.output_name = mapped;
        macro.params = std::move(translated.params);
        macro.expression = std::move(translated.expression);
        macro.returns_bool = translated.returns_bool;
        macro.emit = true;
    }
}

namespace {

std::string escaped_text(const std::string& text) {
    std::string out;
    out.reserve(text.size() + 2);

    for (const char character : text) {
        switch (character) {
        case '"':
            out += "\\\"";
            break;
        case '\\':
            out += "\\\\";
            break;
        case '\n':
            out += "\\n";
            break;
        case '\r':
            out += "\\r";
            break;
        case '\t':
            out += "\\t";
            break;
        default: {
            const auto byte = static_cast<unsigned char>(character);
            if (byte >= 0x20 && byte <= 0x7E) {
                out.push_back(character);
            } else {
                out += std::format("\\x{:02X}", byte);
            }
        }
        }
    }
    return out;
}

std::string float_literal(double value, bool single) {
    std::string text = single ? std::format("{:.9g}", value) : std::format("{:.17g}", value);
    if (text.find('.') == std::string::npos && text.find('e') == std::string::npos &&
        text.find('E') == std::string::npos) {
        text += ".0";
    }
    return text;
}

}

void Translation::emit_macros() {
    bool emitted = false;

    for (const MacroEntry& macro : macros_) {
        if (!macro.emit) {
            continue;
        }

        out_ += "pub const ";
        out_ += macro.output_name;
        out_ += ": ";

        switch (macro.kind) {
        case MacroKind::Integer: {
            ConstantType type = macro.type;
            if (type == ConstantType::Int) {
                const auto value = static_cast<std::int64_t>(macro.bits);
                if (value < std::numeric_limits<std::int32_t>::min() ||
                    value > std::numeric_limits<std::int32_t>::max()) {
                    type = ConstantType::LongLong;
                }
            }
            out_ += constant_type_name(type);
            out_ += " = ";
            out_ += constant_value(macro.bits, type);
            break;
        }
        case MacroKind::Float64:
            out_ += "f64 = ";
            out_ += float_literal(macro.number, false);
            break;
        case MacroKind::Float32:
            out_ += "f32 = ";
            out_ += float_literal(macro.number, true);
            break;
        case MacroKind::Text:
            out_ += "string_view = \"";
            out_ += escaped_text(macro.text);
            out_ += '"';
            break;
        }

        out_ += ";\n";
        emitted = true;
    }

    if (emitted) {
        out_ += '\n';
    }
}

void Translation::emit_function_macros() {
    bool emitted = false;

    for (const FunctionMacroEntry& macro : function_macros_) {
        if (!macro.emit) {
            continue;
        }

        out_ += "pub fn ";
        out_ += macro.output_name;
        out_ += '(';
        for (std::size_t i = 0; i < macro.params.size(); ++i) {
            if (i > 0) {
                out_ += ", ";
            }
            out_ += macro.params[i];
            out_ += ": i64";
        }
        out_ += ") -> ";
        out_ += macro.returns_bool ? "bool" : "i64";
        out_ += " {\n    return ";
        out_ += macro.expression;
        out_ += ";\n}\n\n";
        emitted = true;
    }

    if (emitted) {
        out_ += '\n';
    }
}

}
