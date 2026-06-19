#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace clang {

class MacroInfo;
class Preprocessor;

}

namespace mosaic::c_import {

enum class MacroTokenKind : std::uint8_t {
    Identifier,
    Integer,
    Punctuation,
};

struct MacroToken {
    MacroTokenKind kind = MacroTokenKind::Punctuation;
    std::string text;
};

struct FunctionMacro {
    std::vector<std::string> params;
    std::string expression;
    bool returns_bool = false;
};

[[nodiscard]] bool translate_function_macro(
    std::span<const MacroToken> tokens,
    std::span<const std::string> params,
    FunctionMacro& out
);

[[nodiscard]] bool translate_function_macro(
    const clang::MacroInfo* info,
    const clang::Preprocessor& preprocessor,
    FunctionMacro& out
);

}
