#include "comments/trivia.hpp"

#include <algorithm>

namespace mosaic::fmt {

bool hugs_previous(front::TokenKind kind) {
    switch (kind) {
    case front::TokenKind::RightParen:
    case front::TokenKind::RightBracket:
    case front::TokenKind::RightBrace:
    case front::TokenKind::Comma:
    case front::TokenKind::Semicolon:
    case front::TokenKind::EndOfFile:
        return true;
    default:
        return false;
    }
}

namespace {

using front::TokenKind;

bool encloses_nothing(TokenKind host, TokenKind next) {
    return (host == TokenKind::LeftParen && next == TokenKind::RightParen) ||
        (host == TokenKind::LeftBracket && next == TokenKind::RightBracket) ||
        (host == TokenKind::LeftBrace && next == TokenKind::RightBrace);
}

bool keeps_trailing(TokenKind host, TokenKind next) {
    if (encloses_nothing(host, next)) {
        return false;
    }

    switch (host) {
    case TokenKind::Comma:
    case TokenKind::LeftParen:
    case TokenKind::LeftBracket:
    case TokenKind::LeftBrace:
    case TokenKind::Less:
    case TokenKind::FatArrow:
    case TokenKind::Semicolon:
    case TokenKind::RightBrace:
        return true;
    default:
        break;
    }

    return next == TokenKind::RightParen || next == TokenKind::RightBracket ||
        next == TokenKind::RightBrace || next == TokenKind::EndOfFile;
}

bool is_blank(char c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\f' || c == '\v';
}

std::uint32_t trimmed_end(std::string_view text, std::uint32_t start, std::uint32_t end) {
    while (end > start && is_blank(text[end - 1])) {
        --end;
    }
    return end;
}

std::uint32_t skip_block_comment(std::string_view text, std::uint32_t pos, std::uint32_t limit) {
    std::uint32_t depth = 1;
    pos += 2;

    while (pos < limit && depth > 0) {
        if (text[pos] == '/' && pos + 1 < limit && text[pos + 1] == '*') {
            pos += 2;
            ++depth;
        } else if (text[pos] == '*' && pos + 1 < limit && text[pos + 1] == '/') {
            pos += 2;
            --depth;
        } else {
            ++pos;
        }
    }
    return pos;
}

}

Trivia::Trivia(std::string_view text, std::span<const front::Token> tokens) {
    first_.reserve(tokens.size() + 1);
    token_newlines_.reserve(tokens.size());

    for (std::size_t i = 0; i < text.size(); ++i) {
        const std::size_t newline = text.find('\n', i);
        if (newline == std::string_view::npos) {
            break;
        }
        newline_offsets_.push_back(static_cast<std::uint32_t>(newline));
        i = newline;
    }

    std::uint32_t from = 0;
    for (std::size_t i = 0; i < tokens.size(); ++i) {
        first_.push_back(static_cast<std::uint32_t>(comments_.size()));
        token_newlines_.push_back(0);
        scan_gap(text, tokens, i, from);
        from = tokens[i].start + tokens[i].length;
    }
    first_.push_back(static_cast<std::uint32_t>(comments_.size()));
}

void Trivia::scan_gap(
    std::string_view text,
    std::span<const front::Token> tokens,
    std::size_t token,
    std::uint32_t from
) {
    const std::uint32_t limit = tokens[token].start;
    const std::size_t begin = comments_.size();

    std::uint32_t pos = from;
    std::uint32_t newlines = 0;

    while (pos < limit) {
        const char c = text[pos];
        if (c == '\n') {
            ++newlines;
            ++pos;
            continue;
        }

        if (is_blank(c)) {
            ++pos;
            continue;
        }

        const bool is_line = c == '/' && pos + 1 < limit && text[pos + 1] == '/';
        const bool is_block = c == '/' && pos + 1 < limit && text[pos + 1] == '*';
        if (!is_line && !is_block) {
            break;
        }

        const std::uint32_t start = pos;
        if (is_line) {
            while (pos < limit && text[pos] != '\n') {
                ++pos;
            }
        } else {
            pos = skip_block_comment(text, pos, limit);
        }

        comments_.push_back(
            Comment{
                .start = start,
                .end = trimmed_end(text, start, pos),
                .newlines_before = newlines,
                .line_style = is_line,
            }
        );
        newlines = 0;
    }

    token_newlines_[token] = newlines;
    classify_gap(tokens, token, begin);
}

void Trivia::classify_gap(
    std::span<const front::Token> tokens,
    std::size_t token,
    std::size_t begin
) {
    const std::size_t count = comments_.size() - begin;
    if (count == 0) {
        return;
    }

    std::vector<bool> same_line(count);
    for (std::size_t k = 0; k < count; ++k) {
        const bool anchored = k > 0 ? static_cast<bool>(same_line[k - 1]) : token > 0;
        same_line[k] = comments_[begin + k].newlines_before == 0 && anchored;
    }

    for (std::size_t k = count; k > 0; --k) {
        Comment& comment = comments_[begin + k - 1];
        const bool last = k == count;
        comment.newlines_after =
            last ? token_newlines_[token] : comments_[begin + k].newlines_before;

        const bool enclosed =
            token > 0 && encloses_nothing(tokens[token - 1].kind, tokens[token].kind);
        if (enclosed) {
            comment.placement = Placement::Leading;
        } else if (!same_line[k - 1]) {
            comment.placement = Placement::Leading;
            if (comment.newlines_after == 0) {
                const Placement next = last ? Placement::Before : comments_[begin + k].placement;
                comment.placement =
                    next == Placement::Before ? Placement::Before : Placement::Leading;
            }
        } else if (comment.newlines_after >= 1 || comment.line_style) {
            const bool keep = keeps_trailing(tokens[token - 1].kind, tokens[token].kind);
            comment.placement = keep ? Placement::Trailing : Placement::Leading;
        } else if (!last) {
            const Placement next = comments_[begin + k].placement;
            if (next == Placement::Leading || next == Placement::Before) {
                comment.placement = next;
            } else {
                comment.placement = Placement::After;
            }
        } else {
            comment.placement =
                hugs_previous(tokens[token].kind) ? Placement::After : Placement::Before;
        }
    }
}

bool Trivia::spans_lines(std::uint32_t start, std::uint32_t end) const {
    const auto it = std::lower_bound(newline_offsets_.begin(), newline_offsets_.end(), start);
    return it != newline_offsets_.end() && *it < end;
}

}
