#include "verify/tokens.hpp"

#include <vector>

#include "diagnostics.hpp"
#include "lexer/lexer.hpp"

namespace mosaic::fmt {

namespace {

using front::TokenKind;

struct Normal {
    TokenKind kind = TokenKind::EndOfFile;
    std::string_view text;

    bool operator==(const Normal&) const = default;
};

bool closes_list(TokenKind kind) {
    return kind == TokenKind::RightParen || kind == TokenKind::RightBracket ||
        kind == TokenKind::RightBrace || kind == TokenKind::Greater ||
        kind == TokenKind::ShiftRight;
}

std::vector<Normal> normalize(std::string_view text) {
    base::Diagnostics diagnostics;
    const std::vector<front::Token> tokens = front::tokenize(base::FileId{0}, text, diagnostics);

    std::vector<Normal> result;
    result.reserve(tokens.size());

    for (std::size_t i = 0; i < tokens.size(); ++i) {
        const front::Token& token = tokens[i];
        const std::string_view slice = text.substr(token.start, token.length);

        if (token.kind == TokenKind::EndOfFile) {
            break;
        }

        const TokenKind previous = result.empty() ? TokenKind::EndOfFile : result.back().kind;
        const TokenKind next = i + 1 < tokens.size() ? tokens[i + 1].kind : TokenKind::EndOfFile;

        if (token.kind == TokenKind::Comma &&
            (closes_list(next) || previous == TokenKind::RightBrace)) {
            continue;
        }

        const bool stray = previous == TokenKind::Semicolon || previous == TokenKind::LeftBrace ||
            previous == TokenKind::RightBrace;
        if (token.kind == TokenKind::Semicolon && stray) {
            continue;
        }

        if (token.kind == TokenKind::ShiftRight) {
            result.push_back(Normal{TokenKind::Greater, slice.substr(0, 1)});
            result.push_back(Normal{TokenKind::Greater, slice.substr(1)});
            continue;
        }

        if (token.kind == TokenKind::AmpAmp) {
            result.push_back(Normal{TokenKind::Amp, slice.substr(0, 1)});
            result.push_back(Normal{TokenKind::Amp, slice.substr(1)});
            continue;
        }

        result.push_back(Normal{token.kind, slice});
    }
    return result;
}

}

bool same_token_stream(std::string_view before, std::string_view after) {
    return normalize(before) == normalize(after);
}

}
