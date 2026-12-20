#include "lexer.hpp"

#include <cctype>
#include <charconv>
#include <cstdint>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace mosaic::c_contract {

void add_diagnostic(
    std::vector<Diagnostic>& diagnostics,
    Diagnostic::Severity severity,
    std::string code,
    std::string_view file,
    std::uint32_t offset,
    std::uint32_t length,
    std::uint32_t line,
    std::uint32_t column,
    std::string message
) {
    diagnostics.push_back(
        Diagnostic{
            .severity = severity,
            .code = std::move(code),
            .file = std::string(file),
            .message = std::move(message),
            .line = line,
            .column = column,
            .offset = offset,
            .length = length,
        }
    );
}

Lexer::Lexer(std::string_view file, std::string_view text, std::vector<Diagnostic>& diagnostics) :
    file_(file), text_(text), diagnostics_(diagnostics) {
}

std::vector<Token> Lexer::run() {
    std::vector<Token> tokens;
    while (index_ < text_.size()) {
        const char character = text_[index_];
        if (std::isspace(static_cast<unsigned char>(character)) != 0) {
            advance();
            continue;
        }
        if (character == '/' && index_ + 1 < text_.size() && text_[index_ + 1] == '/') {
            while (index_ < text_.size() && text_[index_] != '\n') {
                advance();
            }
            continue;
        }
        if (character == '/' && index_ + 1 < text_.size() && text_[index_ + 1] == '*') {
            const std::uint32_t start_offset = static_cast<std::uint32_t>(index_);
            const std::uint32_t start_line = line_;
            const std::uint32_t start_column = column_;
            advance();
            advance();
            bool closed = false;
            while (index_ + 1 < text_.size()) {
                if (text_[index_] == '*' && text_[index_ + 1] == '/') {
                    advance();
                    advance();
                    closed = true;
                    break;
                }
                advance();
            }
            if (!closed) {
                add_diagnostic(
                    diagnostics_,
                    Diagnostic::Severity::Error,
                    "E-CONTRACT-SYNTAX",
                    file_,
                    start_offset,
                    static_cast<std::uint32_t>(index_ - start_offset),
                    start_line,
                    start_column,
                    "unterminated block comment"
                );
                break;
            }
            continue;
        }
        if (std::isalpha(static_cast<unsigned char>(character)) != 0 || character == '_') {
            tokens.push_back(identifier());
            continue;
        }
        if (std::isdigit(static_cast<unsigned char>(character)) != 0 ||
            (character == '-' && index_ + 1 < text_.size() &&
             std::isdigit(static_cast<unsigned char>(text_[index_ + 1])) != 0)) {
            tokens.push_back(integer());
            continue;
        }
        if (character == '"') {
            if (auto token = string()) {
                tokens.push_back(std::move(*token));
            }
            continue;
        }
        tokens.push_back(symbol());
    }
    tokens.push_back(
        Token{
            .kind = TokenKind::End,
            .text = {},
            .integer = 0,
            .offset = static_cast<std::uint32_t>(index_),
            .length = 0,
            .line = line_,
            .column = column_,
        }
    );
    return tokens;
}

void Lexer::advance() {
    if (text_[index_] == '\n') {
        ++line_;
        column_ = 1;
    } else {
        ++column_;
    }
    ++index_;
}

Token Lexer::identifier() {
    const std::uint32_t start = static_cast<std::uint32_t>(index_);
    const std::uint32_t line = line_;
    const std::uint32_t column = column_;
    while (index_ < text_.size()) {
        const char character = text_[index_];
        if (std::isalnum(static_cast<unsigned char>(character)) == 0 && character != '_') {
            break;
        }
        advance();
    }
    return Token{
        .kind = TokenKind::Ident,
        .text = std::string(text_.substr(start, static_cast<std::uint32_t>(index_ - start))),
        .offset = start,
        .length = static_cast<std::uint32_t>(index_ - start),
        .line = line,
        .column = column,
    };
}

Token Lexer::integer() {
    const std::uint32_t start = static_cast<std::uint32_t>(index_);
    const std::uint32_t line = line_;
    const std::uint32_t column = column_;
    if (text_[index_] == '-') {
        advance();
    }
    while (index_ < text_.size() && std::isdigit(static_cast<unsigned char>(text_[index_])) != 0) {
        advance();
    }
    const std::string_view text = text_.substr(start, static_cast<std::uint32_t>(index_ - start));
    long long value = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
    if (error != std::errc{} || end != text.data() + text.size()) {
        add_diagnostic(
            diagnostics_,
            Diagnostic::Severity::Error,
            "E-CONTRACT-SYNTAX",
            file_,
            start,
            static_cast<std::uint32_t>(index_ - start),
            line,
            column,
            "integer literal is out of range"
        );
        value = 0;
    }
    return Token{
        .kind = TokenKind::Integer,
        .text = std::string(text),
        .integer = value,
        .offset = start,
        .length = static_cast<std::uint32_t>(index_ - start),
        .line = line,
        .column = column,
    };
}

std::optional<Token> Lexer::string() {
    const std::uint32_t start = static_cast<std::uint32_t>(index_);
    const std::uint32_t line = line_;
    const std::uint32_t column = column_;
    advance();
    std::string value;
    while (index_ < text_.size()) {
        const char character = text_[index_];
        if (character == '"') {
            advance();
            return Token{
                .kind = TokenKind::String,
                .text = std::move(value),
                .offset = start,
                .length = static_cast<std::uint32_t>(index_ - start),
                .line = line,
                .column = column,
            };
        }
        if (character == '\n') {
            break;
        }
        if (character != '\\') {
            value.push_back(character);
            advance();
            continue;
        }
        advance();
        if (index_ >= text_.size()) {
            break;
        }
        const char escaped = text_[index_];
        advance();
        switch (escaped) {
        case '"':
            value.push_back('"');
            break;
        case '\\':
            value.push_back('\\');
            break;
        case 'n':
            value.push_back('\n');
            break;
        case 'r':
            value.push_back('\r');
            break;
        case 't':
            value.push_back('\t');
            break;
        default:
            add_diagnostic(
                diagnostics_,
                Diagnostic::Severity::Error,
                "E-CONTRACT-SYNTAX",
                file_,
                static_cast<std::uint32_t>(index_ - 2),
                2,
                line,
                column,
                "unknown string escape"
            );
            break;
        }
    }
    add_diagnostic(
        diagnostics_,
        Diagnostic::Severity::Error,
        "E-CONTRACT-SYNTAX",
        file_,
        start,
        static_cast<std::uint32_t>(index_ - start),
        line,
        column,
        "unterminated string literal"
    );
    return std::nullopt;
}

Token Lexer::symbol() {
    const std::uint32_t start = static_cast<std::uint32_t>(index_);
    const std::uint32_t line = line_;
    const std::uint32_t column = column_;
    const char first = text_[index_];
    advance();
    auto make = [&](TokenKind kind, std::string text, std::uint32_t length) {
        return Token{
            .kind = kind,
            .text = std::move(text),
            .offset = start,
            .length = length,
            .line = line,
            .column = column,
        };
    };
    const char second = index_ < text_.size() ? text_[index_] : '\0';
    switch (first) {
    case '{':
        return make(TokenKind::LBrace, "{", 1);
    case '}':
        return make(TokenKind::RBrace, "}", 1);
    case '(':
        return make(TokenKind::LParen, "(", 1);
    case ')':
        return make(TokenKind::RParen, ")", 1);
    case ':':
        return make(TokenKind::Colon, ":", 1);
    case ';':
        return make(TokenKind::Semi, ";", 1);
    case ',':
        return make(TokenKind::Comma, ",", 1);
    case '*':
        return make(TokenKind::Star, "*", 1);
    case '=':
        if (second == '=') {
            advance();
            return make(TokenKind::EqEq, "==", 2);
        }
        return make(TokenKind::Eq, "=", 1);
    case '!':
        if (second == '=') {
            advance();
            return make(TokenKind::NotEq, "!=", 2);
        }
        return make(TokenKind::Bang, "!", 1);
    case '<':
        if (second == '=') {
            advance();
            return make(TokenKind::Le, "<=", 2);
        }
        return make(TokenKind::Lt, "<", 1);
    case '>':
        if (second == '=') {
            advance();
            return make(TokenKind::Ge, ">=", 2);
        }
        return make(TokenKind::Gt, ">", 1);
    case '&':
        if (second == '&') {
            advance();
            return make(TokenKind::AndAnd, "&&", 2);
        }
        break;
    case '|':
        if (second == '|') {
            advance();
            return make(TokenKind::OrOr, "||", 2);
        }
        break;
    default:
        break;
    }
    add_diagnostic(
        diagnostics_,
        Diagnostic::Severity::Error,
        "E-CONTRACT-SYNTAX",
        file_,
        start,
        1,
        line,
        column,
        std::format("unexpected character `{}`", first)
    );
    return make(TokenKind::End, std::string(1, first), 1);
}

}
