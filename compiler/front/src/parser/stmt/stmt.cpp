#include "parser/parser.hpp"

namespace mosaic::front {

ExprId Parser::parse_block(bool is_unsafe) {
    const std::uint32_t start = start_offset();

    if (!expect(TokenKind::LeftBrace)) {
        return error_expr(start);
    }

    const StructLiteralScope scope(*this, true);
    return parse_block_body(start, is_unsafe);
}

ExprId Parser::parse_block_body(std::uint32_t start, bool is_unsafe) {
    const NestingGuard guard(*this);
    if (!guard.ok()) {
        return error_expr(start);
    }

    Scratch<StmtId> statements(buffers_.stmts);
    ExprId tail;

    while (!at(TokenKind::RightBrace) && !at(TokenKind::EndOfFile) && !at_block_boundary()) {
        const std::size_t before = pos_;

        const StmtId statement = parse_statement(tail);
        if (statement.valid()) {
            statements.push(statement);
        }

        if (tail.valid()) {
            break;
        }

        if (pos_ == before) {
            advance();
        }
    }

    expect(TokenKind::RightBrace);

    const List<StmtId> list = statements.finish(ast_.stmt_lists);
    return add_expr(start, BlockExpr{.statements = list, .tail = tail, .is_unsafe = is_unsafe});
}

StmtId Parser::parse_statement(ExprId& tail) {
    const std::uint32_t start = start_offset();

    switch (kind_at()) {
    case TokenKind::Semicolon:
        advance();
        return StmtId{};
    case TokenKind::Let:
    case TokenKind::Var:
        return parse_let();
    case TokenKind::Defer:
    case TokenKind::Errdefer:
        return parse_defer();
    default:
        break;
    }

    if (at_nested_item_start()) {
        const ItemId item = parse_item();
        return add_stmt(start, ItemStmt{.item = item});
    }

    const ExprId expr = at_block_like_start() ? parse_primary() : parse_expr();

    if (!eat(TokenKind::Semicolon)) {
        if (at(TokenKind::RightBrace)) {
            tail = expr;
            return StmtId{};
        }

        if (!is_block_like(expr)) {
            error_expected(parse_error::expected, "`;`");
            skip_statement();
        }
    }

    return add_stmt(start, ExprStmt{.expr = expr});
}

StmtId Parser::parse_let() {
    const std::uint32_t start = start_offset();
    const bool is_mut = at(TokenKind::Var);
    advance();

    const PatternId pattern = parse_pattern();

    TypeId type;
    if (eat(TokenKind::Colon)) {
        type = parse_type();
    }

    ExprId init;
    if (eat(TokenKind::Equal)) {
        init = parse_expr();
    } else if (!is_mut) {
        error_expected(parse_error::let_initializer, "`=` (a `let` binding needs an initializer)");
    }

    const List<Attr> attrs = parse_attrs();

    if (!expect(TokenKind::Semicolon)) {
        skip_statement();
    }

    return add_stmt(
        start,
        LetStmt{.pattern = pattern, .type = type, .init = init, .attrs = attrs, .is_mut = is_mut}
    );
}

StmtId Parser::parse_defer() {
    const std::uint32_t start = start_offset();
    const bool on_error = at(TokenKind::Errdefer);
    advance();

    const ExprId body = at(TokenKind::LeftBrace) ? parse_block() : parse_expr();

    if (!eat(TokenKind::Semicolon) && !is_block_like(body)) {
        error_expected(parse_error::expected, "`;`");
        skip_statement();
    }

    return add_stmt(start, DeferStmt{.body = body, .on_error = on_error});
}

bool Parser::at_nested_item_start() const {
    switch (kind_at()) {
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
    case TokenKind::Static:
    case TokenKind::At:
        return true;
    case TokenKind::Unsafe:
        return kind_at(1) == TokenKind::Fn;
    default:
        return false;
    }
}

bool Parser::at_line_start() const {
    const std::uint32_t start = peek().start;
    return start == 0 || text_[start - 1] == '\n';
}

bool Parser::at_block_boundary() const {
    if (!at_item_boundary()) {
        return false;
    }

    return !at_nested_item_start() || at_line_start();
}

bool Parser::at_block_like_start() const {
    switch (kind_at()) {
    case TokenKind::If:
    case TokenKind::Match:
    case TokenKind::While:
    case TokenKind::Loop:
    case TokenKind::For:
    case TokenKind::Label:
    case TokenKind::LeftBrace:
        return true;
    case TokenKind::Unsafe:
        return kind_at(1) == TokenKind::LeftBrace;
    default:
        return false;
    }
}

}
