#include "lexer/token.hpp"

#include <algorithm>
#include <array>
#include <utility>

namespace mosaic::front {

namespace {

struct Keyword {
    std::string_view text;
    TokenKind kind;
};

constexpr std::array keywords{
#define MOSAIC_TOKEN_KEYWORD(name, text) Keyword{text, TokenKind::name},
#include "lexer/token_kinds.def"
};

constexpr bool keywords_are_sorted() {
    return std::ranges::is_sorted(keywords, {}, &Keyword::text);
}

static_assert(keywords_are_sorted(), "token_kinds.def must list keywords alphabetically");

}

std::string_view token_kind_name(TokenKind kind) {
    switch (kind) {
#define MOSAIC_TOKEN_SPECIAL(name, description)                                                    \
    case TokenKind::name:                                                                          \
        return description;
#define MOSAIC_TOKEN_KEYWORD(name, text)                                                           \
    case TokenKind::name:                                                                          \
        return text;
#define MOSAIC_TOKEN_PUNCT(name, text)                                                             \
    case TokenKind::name:                                                                          \
        return text;
#include "lexer/token_kinds.def"
    }
    std::unreachable();
}

std::optional<TokenKind> keyword_kind(std::string_view text) {
    const auto found = std::ranges::lower_bound(keywords, text, {}, &Keyword::text);
    if (found == keywords.end() || found->text != text) {
        return std::nullopt;
    }
    return found->kind;
}

}
