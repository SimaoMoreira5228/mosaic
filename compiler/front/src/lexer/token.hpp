#pragma once

#include <cstdint>
#include <optional>
#include <string_view>

#include "span.hpp"

namespace mosaic::front {

enum class TokenKind : std::uint8_t {
#define MOSAIC_TOKEN_SPECIAL(name, description) name,
#define MOSAIC_TOKEN_KEYWORD(name, text) name,
#define MOSAIC_TOKEN_PUNCT(name, text) name,
#include "lexer/token_kinds.def"
};

struct Token {
    TokenKind kind = TokenKind::EndOfFile;
    std::uint32_t start = 0;
    std::uint32_t length = 0;

    [[nodiscard]] base::Span span() const {
        return base::Span{start, start + length};
    }
};

[[nodiscard]] std::string_view token_kind_name(TokenKind kind);

[[nodiscard]] std::optional<TokenKind> keyword_kind(std::string_view text);

}
