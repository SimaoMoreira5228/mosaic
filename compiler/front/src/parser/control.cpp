#include "parser/parser.hpp"

namespace mosaic::front {

ExprId Parser::parse_if() {
    const std::uint32_t start = start_offset();

    const NestingGuard guard(*this);
    if (!guard.ok()) {
        return error_expr(start);
    }

    advance();

    PatternId pattern;
    if (eat(TokenKind::Let)) {
        pattern = parse_pattern();
        expect(TokenKind::Equal);
    }

    const ExprId condition = parse_condition_expr();
    const ExprId then_branch = parse_block();

    ExprId else_branch;
    if (eat(TokenKind::Else)) {
        else_branch = at(TokenKind::If) ? parse_if() : parse_block();
    }

    return add_expr(
        start,
        IfExpr{
            .condition = condition,
            .pattern = pattern,
            .then_branch = then_branch,
            .else_branch = else_branch,
        }
    );
}

ExprId Parser::parse_match() {
    const std::uint32_t start = start_offset();
    advance();

    const ExprId scrutinee = parse_condition_expr();
    expect(TokenKind::LeftBrace);
    const StructLiteralScope scope(*this, true);

    Scratch<MatchArm> arms(buffers_.arms);
    while (!at(TokenKind::RightBrace) && !at(TokenKind::EndOfFile)) {
        const std::size_t before = pos_;
        const MatchArm arm = parse_match_arm();
        arms.push(arm);

        if (!eat(TokenKind::Comma) && !at(TokenKind::RightBrace) && !is_block_like(arm.body)) {
            error_expected(parse_error::expected, "`,`");
            skip_member();
        }

        if (pos_ == before) {
            advance();
        }
    }

    expect(TokenKind::RightBrace);
    const List<MatchArm> list = arms.finish(ast_.match_arms);
    return add_expr(start, MatchExpr{.scrutinee = scrutinee, .arms = list});
}

MatchArm Parser::parse_match_arm() {
    const std::uint32_t start = start_offset();
    const PatternId pattern = parse_pattern();

    ExprId guard;
    if (eat(TokenKind::If)) {
        guard = parse_expr();
    }

    expect(TokenKind::FatArrow);
    const ExprId body = parse_expr();

    return MatchArm{
        .span = span_from(start),
        .pattern = pattern,
        .guard = guard,
        .body = body,
    };
}

ExprId Parser::parse_while(std::optional<base::Symbol> label, std::uint32_t start) {
    advance();

    PatternId pattern;
    if (eat(TokenKind::Let)) {
        pattern = parse_pattern();
        expect(TokenKind::Equal);
    }

    const ExprId condition = parse_condition_expr();
    const ExprId body = parse_block();

    return add_expr(
        start,
        WhileExpr{.label = label, .condition = condition, .pattern = pattern, .body = body}
    );
}

ExprId Parser::parse_loop(std::optional<base::Symbol> label, std::uint32_t start) {
    advance();

    const ExprId body = parse_block();
    return add_expr(start, LoopExpr{.label = label, .body = body});
}

ExprId Parser::parse_for(std::optional<base::Symbol> label, std::uint32_t start) {
    advance();

    const PatternId pattern = parse_pattern();
    expect(TokenKind::In);
    const ExprId iterable = parse_condition_expr();
    const ExprId body = parse_block();

    return add_expr(
        start,
        ForExpr{.label = label, .pattern = pattern, .iterable = iterable, .body = body}
    );
}

ExprId Parser::parse_labeled() {
    const std::uint32_t start = start_offset();
    const base::Symbol label = symbol_of(advance());
    expect(TokenKind::Colon);

    switch (kind_at()) {
    case TokenKind::While:
        return parse_while(label, start);
    case TokenKind::Loop:
        return parse_loop(label, start);
    case TokenKind::For:
        return parse_for(label, start);
    default:
        error_expected(parse_error::expected, "`loop`, `while` or `for` after a label");
        return error_expr(start);
    }
}

std::optional<base::Symbol> Parser::parse_optional_label() {
    if (!at(TokenKind::Label)) {
        return std::nullopt;
    }

    return symbol_of(advance());
}

ExprId Parser::parse_return() {
    const std::uint32_t start = start_offset();
    advance();

    ExprId value;
    if (at_expression_start()) {
        value = parse_expr();
    }

    return add_expr(start, ReturnExpr{.value = value});
}

ExprId Parser::parse_break() {
    const std::uint32_t start = start_offset();
    advance();

    const std::optional<base::Symbol> label = parse_optional_label();

    ExprId value;
    if (at_expression_start()) {
        value = parse_expr();
    }

    return add_expr(start, BreakExpr{.label = label, .value = value});
}

ExprId Parser::parse_continue() {
    const std::uint32_t start = start_offset();
    advance();

    const std::optional<base::Symbol> label = parse_optional_label();
    return add_expr(start, ContinueExpr{.label = label});
}

}
