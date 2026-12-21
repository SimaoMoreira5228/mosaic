#include "parser/parser.hpp"

#include <algorithm>
#include <format>

#include "lexer/lexer.hpp"

namespace mosaic::front {

namespace {

bool is_quoted_kind(TokenKind kind) {
    return kind > TokenKind::Label;
}

std::string describe(TokenKind kind) {
    if (is_quoted_kind(kind)) {
        return std::format("`{}`", token_kind_name(kind));
    }
    return std::string(token_kind_name(kind));
}

}

void Ast::reserve_for_tokens(std::size_t token_count) {
    exprs.reserve(token_count / 2 + 1);
    stmts.reserve(token_count / 8 + 1);
    types.reserve(token_count / 8 + 1);
    patterns.reserve(token_count / 16 + 1);
    items.reserve(token_count / 32 + 1);
    expr_lists.reserve(token_count / 4 + 1);
    stmt_lists.reserve(token_count / 8 + 1);
    type_lists.reserve(token_count / 16 + 1);
    symbol_lists.reserve(token_count / 8 + 1);
}

Ast parse(
    base::FileId file,
    std::string_view text,
    base::Interner& interner,
    base::Diagnostics& diagnostics
) {
    Ast ast;
    Parser parser(file, text, interner, diagnostics, ast);
    parser.parse_module();
    return ast;
}

Parser::Parser(
    base::FileId file,
    std::string_view text,
    base::Interner& interner,
    base::Diagnostics& diagnostics,
    Ast& ast
) :
    file_(file), text_(text), interner_(interner), diagnostics_(diagnostics), ast_(ast),
    tokens_(tokenize(file, text, diagnostics)), error_symbol_(interner.intern("<error>")) {
    ast_.reserve_for_tokens(tokens_.size());
}

const Token& Parser::peek(std::size_t ahead) const {
    const std::size_t index = std::min(pos_ + ahead, tokens_.size() - 1);
    return tokens_[index];
}

TokenKind Parser::kind_at(std::size_t ahead) const {
    return peek(ahead).kind;
}

bool Parser::at(TokenKind kind) const {
    return peek().kind == kind;
}

bool Parser::at_identifier(std::string_view text, std::size_t ahead) const {
    const Token& token = peek(ahead);
    if (token.kind != TokenKind::Identifier) {
        return false;
    }
    return text_of(token) == text;
}

std::string_view Parser::text_of(const Token& token) const {
    return text_.substr(token.start, token.length);
}

base::Symbol Parser::symbol_of(const Token& token) {
    return interner_.intern(text_of(token));
}

std::uint32_t Parser::start_offset() const {
    return peek().start;
}

base::Span Parser::span_from(std::uint32_t start) const {
    return base::Span{start, std::max(start, previous_end_)};
}

Token Parser::advance() {
    const Token token = peek();
    if (token.kind == TokenKind::EndOfFile) {
        return token;
    }

    ++pos_;
    previous_end_ = token.start + token.length;
    return token;
}

bool Parser::eat(TokenKind kind) {
    if (!at(kind)) {
        return false;
    }

    advance();
    return true;
}

bool Parser::expect(TokenKind kind) {
    if (eat(kind)) {
        return true;
    }

    error_expected(parse_error::expected, describe(kind));
    return false;
}

base::Symbol Parser::expect_identifier() {
    if (!at(TokenKind::Identifier)) {
        error_expected(parse_error::expected, "identifier");
        return error_symbol_;
    }

    return symbol_of(advance());
}

void Parser::split_current(TokenKind remainder) {
    Token& token = tokens_[pos_];
    token.start += 1;
    token.length -= 1;
    token.kind = remainder;
    previous_end_ = token.start;
}

bool Parser::eat_closing_angle() {
    switch (kind_at()) {
    case TokenKind::Greater:
        advance();
        return true;
    case TokenKind::ShiftRight:
        split_current(TokenKind::Greater);
        return true;
    case TokenKind::GreaterEqual:
        split_current(TokenKind::Equal);
        return true;
    case TokenKind::ShiftRightEqual:
        split_current(TokenKind::GreaterEqual);
        return true;
    default:
        error_expected(parse_error::expected, "`>`");
        return false;
    }
}

bool Parser::eat_amp() {
    if (at(TokenKind::Amp)) {
        advance();
        return true;
    }

    if (at(TokenKind::AmpAmp)) {
        split_current(TokenKind::Amp);
        return true;
    }

    return false;
}

void Parser::error(std::string_view code, base::Span span, std::string message) {
    if (aborted_) {
        return;
    }

    if (kind_at() == TokenKind::Unknown) {
        return;
    }

    if (last_error_start_ && span.start <= *last_error_start_) {
        return;
    }

    last_error_start_ = span.start;
    diagnostics_.error(code, file_, span, std::move(message));
}

void Parser::error_expected(std::string_view code, std::string_view what) {
    const Token& token = peek();
    error(code, token.span(), std::format("expected {}, found {}", what, describe(token.kind)));
}

bool Parser::at_item_start() const {
    switch (kind_at()) {
    case TokenKind::Pub:
    case TokenKind::Fn:
    case TokenKind::Struct:
    case TokenKind::Attribute:
    case TokenKind::Generator:
    case TokenKind::Enum:
    case TokenKind::Interface:
    case TokenKind::Extend:
    case TokenKind::Const:
    case TokenKind::Distinct:
    case TokenKind::Type:
    case TokenKind::Test:
    case TokenKind::Static:
    case TokenKind::Unsafe:
    case TokenKind::Import:
    case TokenKind::At:
        return true;
    default:
        return false;
    }
}

bool Parser::at_item_boundary() const {
    switch (kind_at()) {
    case TokenKind::Pub:
    case TokenKind::Fn:
    case TokenKind::Struct:
    case TokenKind::Attribute:
    case TokenKind::Generator:
    case TokenKind::Enum:
    case TokenKind::Interface:
    case TokenKind::Extend:
    case TokenKind::Distinct:
    case TokenKind::Type:
    case TokenKind::Test:
    case TokenKind::Import:
    case TokenKind::Module:
    case TokenKind::At:
        return true;
    default:
        return false;
    }
}

bool Parser::at_statement_start() const {
    switch (kind_at()) {
    case TokenKind::Let:
    case TokenKind::Var:
    case TokenKind::Defer:
    case TokenKind::Errdefer:
    case TokenKind::If:
    case TokenKind::While:
    case TokenKind::Loop:
    case TokenKind::For:
    case TokenKind::Match:
    case TokenKind::Return:
    case TokenKind::Break:
    case TokenKind::Continue:
    case TokenKind::Unsafe:
        return true;
    default:
        return false;
    }
}

void Parser::skip_statement() {
    std::size_t depth = 0;

    while (!at(TokenKind::EndOfFile)) {
        const TokenKind kind = kind_at();

        if (kind == TokenKind::LeftParen || kind == TokenKind::LeftBracket ||
            kind == TokenKind::LeftBrace) {
            ++depth;
        } else if (kind == TokenKind::RightParen || kind == TokenKind::RightBracket) {
            depth -= depth > 0 ? 1 : 0;
        } else if (kind == TokenKind::RightBrace) {
            if (depth == 0) {
                return;
            }
            --depth;
        } else if (kind == TokenKind::Semicolon && depth == 0) {
            advance();
            return;
        } else if (depth == 0 && at_statement_start()) {
            return;
        }

        advance();
    }
}

void Parser::skip_item() {
    const std::size_t begin = pos_;
    std::size_t depth = 0;

    while (!at(TokenKind::EndOfFile)) {
        const TokenKind kind = kind_at();

        if (kind == TokenKind::LeftParen || kind == TokenKind::LeftBracket ||
            kind == TokenKind::LeftBrace) {
            ++depth;
        } else if (kind == TokenKind::RightParen || kind == TokenKind::RightBracket) {
            depth -= depth > 0 ? 1 : 0;
        } else if (kind == TokenKind::RightBrace) {
            depth -= depth > 0 ? 1 : 0;
            if (depth == 0) {
                advance();
                return;
            }
        } else if (kind == TokenKind::Semicolon && depth == 0) {
            advance();
            return;
        } else if (depth == 0 && pos_ > begin && at_item_start()) {
            return;
        }

        advance();
    }
}

void Parser::skip_member() {
    const std::size_t begin = pos_;
    std::size_t depth = 0;

    while (!at(TokenKind::EndOfFile)) {
        const TokenKind kind = kind_at();

        if (kind == TokenKind::LeftParen || kind == TokenKind::LeftBracket ||
            kind == TokenKind::LeftBrace) {
            ++depth;
        } else if (kind == TokenKind::RightParen || kind == TokenKind::RightBracket) {
            depth -= depth > 0 ? 1 : 0;
        } else if (kind == TokenKind::RightBrace) {
            if (depth == 0) {
                return;
            }
            --depth;
            if (depth == 0) {
                advance();
                return;
            }
        } else if (depth == 0 && (kind == TokenKind::Semicolon || kind == TokenKind::Comma)) {
            advance();
            return;
        } else if (depth == 0 && pos_ > begin && (at_item_start() || at_field_start())) {
            return;
        }

        advance();
    }
}

bool Parser::enter_nesting() {
    ++depth_;
    if (aborted_) {
        return false;
    }

    if (depth_ <= max_nesting_depth) {
        return true;
    }

    error(
        parse_error::depth,
        peek().span(),
        std::format("nesting is deeper than the limit of {}", max_nesting_depth)
    );
    aborted_ = true;
    pos_ = tokens_.size() - 1;
    return false;
}

void Parser::leave_nesting() {
    --depth_;
}

ExprId Parser::add_expr(std::uint32_t start, ExprData data) {
    return ast_.exprs.add(Expr{.span = span_from(start), .data = data});
}

TypeId Parser::add_type(std::uint32_t start, TypeData data) {
    return ast_.types.add(Type{.span = span_from(start), .data = data});
}

PatternId Parser::add_pattern(std::uint32_t start, PatternData data) {
    return ast_.patterns.add(Pattern{.span = span_from(start), .data = data});
}

StmtId Parser::add_stmt(std::uint32_t start, StmtData data) {
    return ast_.stmts.add(Stmt{.span = span_from(start), .data = data});
}

ExprId Parser::error_expr(std::uint32_t start) {
    return add_expr(start, ErrorExpr{});
}

TypeId Parser::error_type(std::uint32_t start) {
    return add_type(start, ErrorType{});
}

PatternId Parser::error_pattern(std::uint32_t start) {
    return add_pattern(start, ErrorPattern{});
}

bool Parser::is_block_like(ExprId id) const {
    const ExprData& data = ast_.exprs[id].data;
    return std::holds_alternative<BlockExpr>(data) || std::holds_alternative<IfExpr>(data) ||
        std::holds_alternative<MatchExpr>(data) || std::holds_alternative<LoopExpr>(data) ||
        std::holds_alternative<WhileExpr>(data) || std::holds_alternative<ForExpr>(data);
}

}
