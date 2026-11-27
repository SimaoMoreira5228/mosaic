#include "lexer/lexer.hpp"

#include <array>
#include <cstdint>
#include <format>
#include <string>

#include "utf8.hpp"

namespace mosaic::front {

namespace {

constexpr bool is_digit(char c) {
    return c >= '0' && c <= '9';
}

constexpr bool is_hex_digit(char c) {
    return is_digit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

constexpr bool is_identifier_start(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}

constexpr bool is_identifier_continue(char c) {
    return is_identifier_start(c) || is_digit(c);
}

constexpr bool is_whitespace(char c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v';
}

constexpr std::array<std::string_view, 12> number_suffixes{
    "f32",
    "f64",
    "i16",
    "i32",
    "i64",
    "i8",
    "isize",
    "u16",
    "u32",
    "u64",
    "u8",
    "usize",
};

bool is_number_suffix(std::string_view suffix) {
    for (const auto known : number_suffixes) {
        if (known == suffix) {
            return true;
        }
    }
    return false;
}

std::uint32_t offset(std::size_t value) {
    return static_cast<std::uint32_t>(value);
}

}

Lexer::Lexer(
    base::FileId file,
    std::string_view text,
    base::Diagnostics& diagnostics,
    bool retain_trivia
) : file_(file), text_(text), diagnostics_(diagnostics), retain_trivia_(retain_trivia) {
}

bool Lexer::eat(char expected) {
    if (at_end() || text_[pos_] != expected) {
        return false;
    }
    ++pos_;
    return true;
}

Token Lexer::make(TokenKind kind, std::size_t start) const {
    return Token{
        .kind = kind,
        .start = offset(start),
        .length = offset(pos_ - start),
    };
}

void Lexer::error(std::string_view code, std::size_t start, std::size_t end, std::string message) {
    diagnostics_.error(code, file_, base::Span{offset(start), offset(end)}, std::move(message));
}

Token Lexer::next() {
    if (retain_trivia_) {
        skip_whitespace();
        if (at_end()) {
            return make(TokenKind::EndOfFile, pos_);
        }
        if (peek() == '/' && peek(1) == '/') {
            const std::size_t start = pos_;
            while (!at_end() && peek() != '\n') {
                ++pos_;
            }
            return make(TokenKind::LineComment, start);
        }
        if (peek() == '/' && peek(1) == '*') {
            const std::size_t start = pos_;
            skip_block_comment();
            return make(TokenKind::BlockComment, start);
        }
    } else {
        skip_trivia();
    }

    const std::size_t start = pos_;
    if (at_end()) {
        return make(TokenKind::EndOfFile, start);
    }

    const char c = peek();
    if (c == 'c' && peek(1) == '"') {
        ++pos_;
        Token token = string(start);
        token.kind = TokenKind::CString;
        return token;
    }
    if (is_identifier_start(c)) {
        return identifier(start);
    }
    if (is_digit(c)) {
        return number(start);
    }
    if (c == '"') {
        return string(start);
    }
    if (c == '\'') {
        return char_or_label(start);
    }
    return punctuation(start);
}

void Lexer::skip_trivia() {
    while (!at_end()) {
        const char c = peek();
        if (is_whitespace(c)) {
            ++pos_;
            continue;
        }

        if (c == '/' && peek(1) == '/') {
            while (!at_end() && peek() != '\n') {
                ++pos_;
            }
            continue;
        }

        if (c == '/' && peek(1) == '*') {
            skip_block_comment();
            continue;
        }

        return;
    }
}

void Lexer::skip_whitespace() {
    while (!at_end() && is_whitespace(peek())) {
        ++pos_;
    }
}

void Lexer::skip_block_comment() {
    const std::size_t start = pos_;
    pos_ += 2;

    std::size_t depth = 1;
    while (!at_end() && depth > 0) {
        if (peek() == '/' && peek(1) == '*') {
            pos_ += 2;
            ++depth;
        } else if (peek() == '*' && peek(1) == '/') {
            pos_ += 2;
            --depth;
        } else {
            ++pos_;
        }
    }

    if (depth > 0) {
        error("E-LEX-UNTERMINATED-COMMENT", start, start + 2, "unterminated block comment");
    }
}

Token Lexer::identifier(std::size_t start) {
    while (is_identifier_continue(peek())) {
        ++pos_;
    }

    const auto keyword = keyword_kind(text_.substr(start, pos_ - start));
    return make(keyword.value_or(TokenKind::Identifier), start);
}

Token Lexer::number(std::size_t start) {
    TokenKind kind = TokenKind::Integer;

    const bool member_index = start >= 2 && text_[start - 1] == '.' && text_[start - 2] != '.';
    if (member_index) {
        while (is_digit(peek())) {
            ++pos_;
        }
        return make(kind, start);
    }

    const char radix = peek(1);
    const bool prefixed = peek() == '0' && (radix == 'x' || radix == 'b' || radix == 'o');
    if (prefixed) {
        pos_ += 2;
        scan_radix_digits(start);
    } else {
        while (is_digit(peek()) || peek() == '_') {
            ++pos_;
        }
        scan_decimal_fraction_and_exponent(kind);
    }

    scan_number_suffix(kind);
    return make(kind, start);
}

void Lexer::scan_radix_digits(std::size_t start) {
    const char radix = text_[start + 1];
    const std::size_t digits_start = pos_;
    std::size_t digit_count = 0;

    while (radix == 'x' ? is_hex_digit(peek()) || peek() == '_'
                        : is_digit(peek()) || peek() == '_') {
        const char c = peek();
        if (c != '_') {
            ++digit_count;
        }

        const bool invalid_binary = radix == 'b' && c != '_' && c != '0' && c != '1';
        const bool invalid_octal = radix == 'o' && c != '_' && c > '7';
        if (invalid_binary || invalid_octal) {
            error(
                "E-LEX-NUMBER-DIGIT",
                pos_,
                pos_ + 1,
                std::format(
                    "invalid digit '{}' in {} literal",
                    c,
                    radix == 'b' ? "binary" : "octal"
                )
            );
        }
        ++pos_;
    }

    if (digit_count == 0) {
        error("E-LEX-NUMBER-DIGITS", start, digits_start, "expected digits after radix prefix");
    }
}

void Lexer::scan_decimal_fraction_and_exponent(TokenKind& kind) {
    if (peek() == '.' && is_digit(peek(1))) {
        kind = TokenKind::Float;
        ++pos_;
        while (is_digit(peek()) || peek() == '_') {
            ++pos_;
        }
    }

    const bool has_exponent_marker = peek() == 'e' || peek() == 'E';
    if (!has_exponent_marker) {
        return;
    }

    const bool signed_exponent = peek(1) == '+' || peek(1) == '-';
    const std::size_t digit_offset = signed_exponent ? 2 : 1;
    if (!is_digit(peek(digit_offset))) {
        return;
    }

    kind = TokenKind::Float;
    pos_ += digit_offset;
    while (is_digit(peek()) || peek() == '_') {
        ++pos_;
    }
}

void Lexer::scan_number_suffix(TokenKind& kind) {
    if (!is_identifier_start(peek())) {
        return;
    }

    const std::size_t suffix_start = pos_;
    while (is_identifier_continue(peek())) {
        ++pos_;
    }

    const std::string_view suffix = text_.substr(suffix_start, pos_ - suffix_start);
    if (!is_number_suffix(suffix)) {
        error(
            "E-LEX-NUMBER-SUFFIX",
            suffix_start,
            pos_,
            std::format("invalid suffix '{}' on numeric literal", suffix)
        );
        return;
    }

    if (suffix.front() == 'f') {
        kind = TokenKind::Float;
    }
}

Token Lexer::string(std::size_t start) {
    ++pos_;

    while (true) {
        if (at_end() || peek() == '\n') {
            error("E-LEX-UNTERMINATED-STRING", start, start + 1, "unterminated string literal");
            break;
        }

        const char c = peek();
        if (c == '"') {
            ++pos_;
            break;
        }

        if (c == '\\') {
            scan_escape();
        } else {
            ++pos_;
        }
    }

    return make(TokenKind::String, start);
}

Token Lexer::char_or_label(std::size_t start) {
    ++pos_;

    if (is_identifier_start(peek())) {
        std::size_t end = pos_;
        while (end < text_.size() && is_identifier_continue(text_[end])) {
            ++end;
        }

        const bool single_character = end - pos_ == 1;
        const bool closed = end < text_.size() && text_[end] == '\'';
        if (!(single_character && closed)) {
            pos_ = end;
            return make(TokenKind::Label, start);
        }
    }

    if (at_end() || peek() == '\n') {
        error("E-LEX-UNTERMINATED-CHAR", start, start + 1, "unterminated character literal");
        return make(TokenKind::Char, start);
    }

    if (peek() == '\'') {
        ++pos_;
        error("E-LEX-EMPTY-CHAR", start, pos_, "empty character literal");
        return make(TokenKind::Char, start);
    }

    if (peek() == '\\') {
        scan_escape();
    } else {
        pos_ += base::utf8_sequence_length(static_cast<unsigned char>(peek()));
    }

    if (!eat('\'')) {
        error("E-LEX-UNTERMINATED-CHAR", start, start + 1, "unterminated character literal");
    }
    return make(TokenKind::Char, start);
}

void Lexer::scan_escape() {
    const std::size_t escape_start = pos_;
    ++pos_;

    if (at_end() || peek() == '\n') {
        return;
    }

    const char kind = peek();
    ++pos_;

    switch (kind) {
    case 'n':
    case 'r':
    case 't':
    case '0':
    case '\\':
    case '"':
    case '\'':
        return;
    case 'x': {
        const bool valid = is_hex_digit(peek()) && is_hex_digit(peek(1)) && peek() <= '7';
        if (!valid) {
            error(
                "E-LEX-ESCAPE",
                escape_start,
                pos_,
                "\\x escape needs two hex digits and a value up to 7F"
            );
            return;
        }
        pos_ += 2;
        return;
    }
    case 'u':
        scan_unicode_escape(escape_start);
        return;
    default:
        pos_ += base::utf8_sequence_length(static_cast<unsigned char>(kind)) - 1;
        error("E-LEX-ESCAPE", escape_start, pos_, "unknown escape sequence");
        return;
    }
}

void Lexer::scan_unicode_escape(std::size_t escape_start) {
    if (!eat('{')) {
        error("E-LEX-ESCAPE", escape_start, pos_, "\\u escape must look like \\u{1F600}");
        return;
    }

    std::uint32_t value = 0;
    std::size_t digits = 0;
    while (is_hex_digit(peek())) {
        const char c = peek();
        const std::uint32_t digit = is_digit(c) ? static_cast<std::uint32_t>(c - '0')
                                                : static_cast<std::uint32_t>((c | 0x20) - 'a' + 10);
        value = digits < 8 ? value * 16 + digit : value;
        ++digits;
        ++pos_;
    }

    if (!eat('}')) {
        error("E-LEX-ESCAPE", escape_start, pos_, "unterminated \\u escape");
        return;
    }

    const bool surrogate = value >= 0xD800 && value <= 0xDFFF;
    if (digits == 0 || digits > 6 || value > 0x10FFFF || surrogate) {
        error("E-LEX-ESCAPE", escape_start, pos_, "\\u escape is not a valid Unicode scalar value");
    }
}

Token Lexer::punctuation(std::size_t start) {
    const char c = peek();
    ++pos_;

    switch (c) {
    case '(':
        return make(TokenKind::LeftParen, start);
    case ')':
        return make(TokenKind::RightParen, start);
    case '{':
        return make(TokenKind::LeftBrace, start);
    case '}':
        return make(TokenKind::RightBrace, start);
    case '[':
        return make(TokenKind::LeftBracket, start);
    case ']':
        return make(TokenKind::RightBracket, start);
    case ';':
        return make(TokenKind::Semicolon, start);
    case ',':
        return make(TokenKind::Comma, start);
    case ':':
        return make(TokenKind::Colon, start);
    case '@':
        return make(TokenKind::At, start);
    case '~':
        return make(TokenKind::Tilde, start);
    case '.':
        return make(eat('.') ? TokenKind::DotDot : TokenKind::Dot, start);
    case '+':
        return make(eat('=') ? TokenKind::PlusEqual : TokenKind::Plus, start);
    case '-':
        if (eat('>')) {
            return make(TokenKind::Arrow, start);
        }
        return make(eat('=') ? TokenKind::MinusEqual : TokenKind::Minus, start);
    case '*':
        return make(eat('=') ? TokenKind::StarEqual : TokenKind::Star, start);
    case '/':
        return make(eat('=') ? TokenKind::SlashEqual : TokenKind::Slash, start);
    case '%':
        return make(eat('=') ? TokenKind::PercentEqual : TokenKind::Percent, start);
    case '^':
        return make(eat('=') ? TokenKind::CaretEqual : TokenKind::Caret, start);
    case '!':
        return make(eat('=') ? TokenKind::BangEqual : TokenKind::Bang, start);
    case '=':
        if (eat('>')) {
            return make(TokenKind::FatArrow, start);
        }
        return make(eat('=') ? TokenKind::EqualEqual : TokenKind::Equal, start);
    case '&':
        if (eat('&')) {
            return make(TokenKind::AmpAmp, start);
        }
        return make(eat('=') ? TokenKind::AmpEqual : TokenKind::Amp, start);
    case '|':
        if (eat('|')) {
            return make(TokenKind::PipePipe, start);
        }
        return make(eat('=') ? TokenKind::PipeEqual : TokenKind::Pipe, start);
    case '<':
        if (eat('<')) {
            return make(eat('=') ? TokenKind::ShiftLeftEqual : TokenKind::ShiftLeft, start);
        }
        return make(eat('=') ? TokenKind::LessEqual : TokenKind::Less, start);
    case '>':
        if (eat('>')) {
            return make(eat('=') ? TokenKind::ShiftRightEqual : TokenKind::ShiftRight, start);
        }
        return make(eat('=') ? TokenKind::GreaterEqual : TokenKind::Greater, start);
    default:
        pos_ = start;
        return unknown(start);
    }
}

Token Lexer::unknown(std::size_t start) {
    pos_ += base::utf8_sequence_length(static_cast<unsigned char>(peek()));
    error(
        "E-LEX-UNEXPECTED-CHARACTER",
        start,
        pos_,
        std::format("unexpected character '{}'", text_.substr(start, pos_ - start))
    );
    return make(TokenKind::Unknown, start);
}

std::vector<Token>
tokenize(base::FileId file, std::string_view text, base::Diagnostics& diagnostics) {
    std::vector<Token> tokens;
    tokens.reserve(text.size() / 4 + 1);

    Lexer lexer(file, text, diagnostics);
    while (true) {
        const Token token = lexer.next();
        tokens.push_back(token);
        if (token.kind == TokenKind::EndOfFile) {
            break;
        }
    }
    return tokens;
}

std::vector<Token>
tokenize_with_trivia(base::FileId file, std::string_view text, base::Diagnostics& diagnostics) {
    std::vector<Token> tokens;
    tokens.reserve(text.size() / 4 + 1);

    Lexer lexer(file, text, diagnostics, true);
    while (true) {
        const Token token = lexer.next();
        tokens.push_back(token);
        if (token.kind == TokenKind::EndOfFile) {
            break;
        }
    }
    return tokens;
}

}
