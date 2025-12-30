#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

#include "lexer/token.hpp"

namespace mosaic::fmt {

enum class Placement : std::uint8_t {
    Trailing,
    After,
    Before,
    Leading,
};

struct Comment {
    std::uint32_t start = 0;
    std::uint32_t end = 0;
    std::uint32_t newlines_before = 0;
    std::uint32_t newlines_after = 0;
    Placement placement = Placement::Leading;
    bool line_style = false;
};

[[nodiscard]] bool hugs_previous(front::TokenKind kind);

class Trivia {
  public:
    Trivia(std::string_view text, std::span<const front::Token> tokens);

    [[nodiscard]] const Comment& comment(std::size_t index) const {
        return comments_[index];
    }

    [[nodiscard]] std::size_t comment_count() const {
        return comments_.size();
    }

    [[nodiscard]] std::size_t gap_begin(std::size_t token) const {
        return first_[token];
    }

    [[nodiscard]] std::size_t gap_end(std::size_t token) const {
        return first_[token + 1];
    }

    [[nodiscard]] std::uint32_t newlines_before_token(std::size_t token) const {
        return token_newlines_[token];
    }

    [[nodiscard]] bool spans_lines(std::uint32_t start, std::uint32_t end) const;

  private:
    void scan_gap(
        std::string_view text,
        std::span<const front::Token> tokens,
        std::size_t token,
        std::uint32_t from
    );
    void classify_gap(std::span<const front::Token> tokens, std::size_t token, std::size_t begin);

    std::vector<Comment> comments_;
    std::vector<std::uint32_t> first_;
    std::vector<std::uint32_t> token_newlines_;
    std::vector<std::uint32_t> newline_offsets_;
};

}
