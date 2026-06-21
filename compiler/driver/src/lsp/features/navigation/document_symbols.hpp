#pragma once

#include <cstdint>
#include <string_view>

#include "lsp/protocol/json.hpp"
#include "run/pipeline.hpp"

namespace mosaic::lsp {

enum class OutlineKind : std::uint8_t {
    Module,
    Struct,
    Enum,
    Variant,
    Field,
    Function,
    Method,
    Constant,
    Interface,
    TypeAlias,
    Test,
};

[[nodiscard]] std::int64_t symbol_kind(OutlineKind kind);

[[nodiscard]] Json
document_symbols_result(const driver::Compilation& compilation, std::string_view document_uri);

}
