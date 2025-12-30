#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

#include "comments/trivia.hpp"
#include "doc/doc.hpp"
#include "lexer/token.hpp"

namespace mosaic::fmt {

class Cursor {
  public:
    Cursor(std::string_view text, std::vector<front::Token> tokens, DocArena& arena);

    [[nodiscard]] const front::Token& peek(std::size_t ahead = 0) const;
    [[nodiscard]] front::TokenKind kind(std::size_t ahead = 0) const;
    [[nodiscard]] bool at(front::TokenKind kind) const;

    DocId take(front::TokenKind kind);
    DocId take_any();
    DocId skip(front::TokenKind kind);
    DocId take_ampersand();
    DocId take_closing_angle();

    DocId dangling(bool after_content, bool break_first);

    [[nodiscard]] bool blank_before() const;
    [[nodiscard]] bool has_leading_comments() const;
    [[nodiscard]] bool spans_lines(std::uint32_t start, std::uint32_t end) const;
    [[nodiscard]] std::size_t count_open_parens(std::uint32_t limit) const;
    [[nodiscard]] bool failed() const {
        return failed_;
    }
    [[nodiscard]] bool all_comments_consumed() const;

  private:
    DocId emit(DocId text, bool whole);
    DocId split(front::TokenKind remainder);
    DocId leading_docs();
    DocId trailing_docs();

    std::string_view text_;
    std::vector<front::Token> tokens_;
    DocArena& arena_;
    Trivia trivia_;
    std::size_t pos_ = 0;
    std::size_t next_comment_ = 0;
    bool failed_ = false;
};

}
