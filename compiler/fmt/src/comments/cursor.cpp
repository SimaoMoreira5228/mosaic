#include "comments/cursor.hpp"

#include <algorithm>
#include <string>
#include <utility>

namespace mosaic::fmt {

using front::TokenKind;

namespace {

bool closes(TokenKind next) {
    return next == TokenKind::RightParen || next == TokenKind::RightBracket ||
        next == TokenKind::RightBrace;
}

bool breaks_group(TokenKind host) {
    switch (host) {
    case TokenKind::Comma:
    case TokenKind::LeftParen:
    case TokenKind::LeftBracket:
    case TokenKind::LeftBrace:
    case TokenKind::Less:
    case TokenKind::FatArrow:
        return true;
    default:
        return false;
    }
}

}

Cursor::Cursor(std::string_view text, std::vector<front::Token> tokens, DocArena& arena) :
    text_(text), tokens_(std::move(tokens)), arena_(arena), trivia_(text_, tokens_) {
}

const front::Token& Cursor::peek(std::size_t ahead) const {
    return tokens_[std::min(pos_ + ahead, tokens_.size() - 1)];
}

TokenKind Cursor::kind(std::size_t ahead) const {
    return peek(ahead).kind;
}

bool Cursor::at(TokenKind expected) const {
    return peek().kind == expected;
}

DocId Cursor::take(TokenKind expected) {
    if (!at(expected)) {
        failed_ = true;
        return arena_.nil();
    }

    const front::Token& token = peek();
    return emit(arena_.source(token.start, token.length), true);
}

DocId Cursor::take_any() {
    if (at(TokenKind::EndOfFile)) {
        failed_ = true;
        return arena_.nil();
    }

    const front::Token& token = peek();
    return emit(arena_.source(token.start, token.length), true);
}

DocId Cursor::skip(TokenKind expected) {
    if (!at(expected)) {
        failed_ = true;
        return arena_.nil();
    }
    return emit(arena_.nil(), true);
}

DocId Cursor::take_ampersand() {
    if (at(TokenKind::AmpAmp)) {
        return split(TokenKind::Amp);
    }
    return take(TokenKind::Amp);
}

DocId Cursor::take_closing_angle() {
    switch (kind()) {
    case TokenKind::Greater:
        return take(TokenKind::Greater);
    case TokenKind::ShiftRight:
        return split(TokenKind::Greater);
    case TokenKind::GreaterEqual:
        return split(TokenKind::Equal);
    case TokenKind::ShiftRightEqual:
        return split(TokenKind::GreaterEqual);
    default:
        failed_ = true;
        return arena_.nil();
    }
}

DocId Cursor::split(TokenKind remainder) {
    front::Token& token = tokens_[pos_];
    const DocId first = emit(arena_.source(token.start, 1), false);

    token.start += 1;
    token.length -= 1;
    token.kind = remainder;
    return first;
}

DocId Cursor::emit(DocId text, bool whole) {
    const std::size_t mark = arena_.mark();
    arena_.push(leading_docs());
    arena_.push(text);

    if (whole) {
        arena_.push(trailing_docs());
        ++pos_;
    }
    return arena_.concat_from(mark);
}

DocId Cursor::leading_docs() {
    const std::size_t end = trivia_.gap_end(pos_);
    const std::size_t mark = arena_.mark();
    std::size_t count = 0;
    bool blank_follows = false;

    while (next_comment_ < end) {
        const Comment& comment = trivia_.comment(next_comment_);
        if (comment.placement != Placement::Leading && comment.placement != Placement::Before) {
            break;
        }

        const DocId text = arena_.source(comment.start, comment.end - comment.start);
        if (comment.placement == Placement::Before) {
            arena_.push(arena_.soft_space());
            arena_.push(text);
            if (!hugs_previous(tokens_[pos_].kind)) {
                arena_.push(arena_.literal(" "));
            }
            ++next_comment_;
            ++count;
            continue;
        }

        if (count > 0 && comment.newlines_before >= 2) {
            arena_.push(arena_.hard_line());
        }
        if (comment.newlines_before > 0 || count == 0) {
            arena_.push(arena_.line_start());
        }

        arena_.push(text);
        if (arena_.node(text).multiline) {
            arena_.push(arena_.break_parent());
        }

        if (comment.newlines_after == 0) {
            if (!hugs_previous(tokens_[pos_].kind)) {
                arena_.push(arena_.literal(" "));
            }
        } else {
            arena_.push(arena_.hard_line());
        }

        ++next_comment_;
        ++count;
        blank_follows = comment.newlines_after >= 2;
    }

    if (blank_follows) {
        arena_.push(arena_.hard_line());
    }
    return arena_.concat_from(mark);
}

DocId Cursor::trailing_docs() {
    const std::size_t end = trivia_.gap_end(pos_ + 1);
    const TokenKind host = tokens_[pos_].kind;
    const std::size_t mark = arena_.mark();

    while (next_comment_ < end) {
        const Comment& comment = trivia_.comment(next_comment_);
        if (comment.placement != Placement::After && comment.placement != Placement::Trailing) {
            break;
        }

        const std::string_view text = text_.substr(comment.start, comment.end - comment.start);
        if (comment.placement == Placement::After) {
            arena_.push(arena_.literal(" "));
            arena_.push(arena_.source(comment.start, comment.end - comment.start));
        } else {
            const DocId suffix = arena_.literal(std::string(" ").append(text));
            arena_.push(arena_.line_suffix(suffix));
            const bool hosted =
                !closes(host) && (breaks_group(host) || closes(tokens_[pos_ + 1].kind));
            if (comment.line_style && hosted) {
                arena_.push(arena_.break_parent());
            }
        }
        ++next_comment_;
    }

    return arena_.concat_from(mark);
}

DocId Cursor::dangling(bool after_content, bool break_first) {
    const std::size_t end = trivia_.gap_end(pos_);
    const std::size_t mark = arena_.mark();
    std::size_t count = 0;

    while (next_comment_ < end) {
        const Comment& comment = trivia_.comment(next_comment_);
        if (comment.placement != Placement::Leading && comment.placement != Placement::Before) {
            break;
        }

        if (count == 0) {
            if (after_content && comment.newlines_before >= 2) {
                arena_.push(arena_.hard_line());
            }
            if (break_first || after_content) {
                arena_.push(arena_.hard_line());
            }
        } else if (comment.newlines_before == 0) {
            arena_.push(arena_.literal(" "));
        } else {
            arena_.push(arena_.hard_line());
            if (comment.newlines_before >= 2) {
                arena_.push(arena_.hard_line());
            }
        }

        arena_.push(arena_.source(comment.start, comment.end - comment.start));
        ++next_comment_;
        ++count;
    }

    return arena_.concat_from(mark);
}

bool Cursor::blank_before() const {
    if (next_comment_ < trivia_.gap_end(pos_)) {
        return trivia_.comment(next_comment_).newlines_before >= 2;
    }
    return trivia_.newlines_before_token(pos_) >= 2;
}

bool Cursor::has_leading_comments() const {
    if (next_comment_ >= trivia_.gap_end(pos_)) {
        return false;
    }

    const Placement placement = trivia_.comment(next_comment_).placement;
    return placement == Placement::Leading || placement == Placement::Before;
}

bool Cursor::spans_lines(std::uint32_t start, std::uint32_t end) const {
    return trivia_.spans_lines(start, end);
}

std::size_t Cursor::count_open_parens(std::uint32_t limit) const {
    std::size_t count = 0;
    while (peek(count).kind == TokenKind::LeftParen && peek(count).start < limit) {
        ++count;
    }
    return count;
}

bool Cursor::all_comments_consumed() const {
    return next_comment_ == trivia_.comment_count();
}

}
