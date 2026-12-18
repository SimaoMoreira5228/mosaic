#include "names/names.hpp"

#include <cctype>

namespace mosaic::c_import {

namespace {

constexpr std::string_view keyword_names[] = {
    "as",        "break", "const",  "continue", "defer",  "distinct", "else",   "enum",
    "extend",    "false", "fn",     "for",      "if",     "impl",     "import", "in",
    "interface", "let",   "loop",   "match",    "module", "move",     "mut",    "null",
    "pub",       "raw",   "return", "self",     "static", "struct",   "test",   "true",
    "try",       "type",  "unsafe", "var",      "while",
};

constexpr std::string_view reserved_names[] = {
    "void",      "bool",        "char",    "byte",       "string",  "string_view", "c_string_view",
    "byte_view", "i8",          "i16",     "i32",        "i64",     "isize",       "u8",
    "u16",       "u32",         "u64",     "usize",      "f32",     "f64",         "c_char",
    "c_short",   "c_int",       "c_long",  "c_longlong", "c_uchar", "c_ushort",    "c_uint",
    "c_ulong",   "c_ulonglong", "c_float", "c_double",   "c_size",  "Option",      "Result",
    "slice",     "slice_mut",   "Copy",    "Eq",         "Ordered", "Add",         "Sub",
    "Mul",       "Div",         "Rem",     "Allocator",  "From",    "Fn",          "Detached",
    "Linear",    "Index",       "Self",    "error",
};

}

bool keyword(std::string_view name) {
    for (const std::string_view entry : keyword_names) {
        if (name == entry) {
            return true;
        }
    }
    return false;
}

bool reserved(std::string_view name) {
    for (const std::string_view entry : reserved_names) {
        if (name == entry) {
            return true;
        }
    }
    return false;
}

bool listed(std::string_view name) {
    return keyword(name) || reserved(name);
}

bool identifier(std::string_view name) {
    if (name.empty() || std::isdigit(static_cast<unsigned char>(name.front())) != 0) {
        return false;
    }

    for (const char character : name) {
        const bool word = (character >= '0' && character <= '9') ||
            (character >= 'a' && character <= 'z') || (character >= 'A' && character <= 'Z') ||
            character == '_';
        if (!word) {
            return false;
        }
    }
    return true;
}

std::string sanitized(std::string_view name) {
    std::string result;
    result.reserve(name.size() + 2);

    for (const char character : name) {
        const bool word = (character >= '0' && character <= '9') ||
            (character >= 'a' && character <= 'z') || (character >= 'A' && character <= 'Z') ||
            character == '_';
        result.push_back(word ? character : '_');
    }

    if (result.empty() || std::isdigit(static_cast<unsigned char>(result.front())) != 0) {
        result.insert(result.begin(), '_');
    }
    if (listed(result)) {
        result += "_t";
    }
    return result;
}

}
