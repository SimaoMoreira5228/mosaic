#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

#include "diagnostics.hpp"
#include "lexer/token.hpp"
#include "span.hpp"

namespace mosaic::front {

class Lexer {
  public:
    Lexer(
        base::FileId file,
        std::string_view text,
        base::Diagnostics& diagnostics,
        bool retain_trivia = false
    );

    [[nodiscard]] Token next();

  private:
    [[nodiscard]] bool at_end() const {
        return pos_ >= text_.size();
    }

    [[nodiscard]] char peek(std::size_t ahead = 0) const {
        return pos_ + ahead < text_.size() ? text_[pos_ + ahead] : '\0';
    }

    bool eat(char expected);

    void skip_trivia();
    void skip_whitespace();
    void skip_block_comment();

    [[nodiscard]] Token make(TokenKind kind, std::size_t start) const;
    [[nodiscard]] Token identifier(std::size_t start);
    [[nodiscard]] Token number(std::size_t start);
    [[nodiscard]] Token string(std::size_t start);
    [[nodiscard]] Token char_or_label(std::size_t start);
    [[nodiscard]] Token punctuation(std::size_t start);
    [[nodiscard]] Token unknown(std::size_t start);

    void scan_radix_digits(std::size_t start);
    void scan_decimal_fraction_and_exponent(TokenKind& kind);
    void scan_number_suffix(TokenKind& kind);
    void scan_escape();
    void scan_unicode_escape(std::size_t escape_start);

    void error(std::string_view code, std::size_t start, std::size_t end, std::string message);

    base::FileId file_;
    std::string_view text_;
    base::Diagnostics& diagnostics_;
    std::size_t pos_ = 0;
    bool retain_trivia_ = false;
};

[[nodiscard]] std::vector<Token>
tokenize(base::FileId file, std::string_view text, base::Diagnostics& diagnostics);

[[nodiscard]] std::vector<Token>
tokenize_with_trivia(base::FileId file, std::string_view text, base::Diagnostics& diagnostics);

}
