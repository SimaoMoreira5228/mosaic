#include "parser/parser.hpp"

namespace mosaic::front {

namespace {

constexpr int assign_precedence = 1;
constexpr int range_precedence = 2;
constexpr int cast_precedence = 12;
constexpr std::size_t generic_scan_limit = 64;

struct BinaryInfo {
    BinaryOp op;
    int precedence;
    bool right_associative;
};

std::optional<BinaryInfo> binary_info(TokenKind kind) {
    using Op = BinaryOp;
    switch (kind) {
    case TokenKind::Equal:
        return BinaryInfo{Op::Assign, assign_precedence, true};
    case TokenKind::PlusEqual:
        return BinaryInfo{Op::AddAssign, assign_precedence, true};
    case TokenKind::MinusEqual:
        return BinaryInfo{Op::SubAssign, assign_precedence, true};
    case TokenKind::StarEqual:
        return BinaryInfo{Op::MulAssign, assign_precedence, true};
    case TokenKind::SlashEqual:
        return BinaryInfo{Op::DivAssign, assign_precedence, true};
    case TokenKind::PercentEqual:
        return BinaryInfo{Op::RemAssign, assign_precedence, true};
    case TokenKind::AmpEqual:
        return BinaryInfo{Op::BitAndAssign, assign_precedence, true};
    case TokenKind::PipeEqual:
        return BinaryInfo{Op::BitOrAssign, assign_precedence, true};
    case TokenKind::CaretEqual:
        return BinaryInfo{Op::BitXorAssign, assign_precedence, true};
    case TokenKind::ShiftLeftEqual:
        return BinaryInfo{Op::ShlAssign, assign_precedence, true};
    case TokenKind::ShiftRightEqual:
        return BinaryInfo{Op::ShrAssign, assign_precedence, true};
    case TokenKind::PipePipe:
        return BinaryInfo{Op::Or, 3, false};
    case TokenKind::AmpAmp:
        return BinaryInfo{Op::And, 4, false};
    case TokenKind::EqualEqual:
        return BinaryInfo{Op::Eq, 5, false};
    case TokenKind::BangEqual:
        return BinaryInfo{Op::Ne, 5, false};
    case TokenKind::Less:
        return BinaryInfo{Op::Lt, 5, false};
    case TokenKind::Greater:
        return BinaryInfo{Op::Gt, 5, false};
    case TokenKind::LessEqual:
        return BinaryInfo{Op::Le, 5, false};
    case TokenKind::GreaterEqual:
        return BinaryInfo{Op::Ge, 5, false};
    case TokenKind::Pipe:
        return BinaryInfo{Op::BitOr, 6, false};
    case TokenKind::Caret:
        return BinaryInfo{Op::BitXor, 7, false};
    case TokenKind::Amp:
        return BinaryInfo{Op::BitAnd, 8, false};
    case TokenKind::ShiftLeft:
        return BinaryInfo{Op::Shl, 9, false};
    case TokenKind::ShiftRight:
        return BinaryInfo{Op::Shr, 9, false};
    case TokenKind::Plus:
        return BinaryInfo{Op::Add, 10, false};
    case TokenKind::Minus:
        return BinaryInfo{Op::Sub, 10, false};
    case TokenKind::Star:
        return BinaryInfo{Op::Mul, 11, false};
    case TokenKind::Slash:
        return BinaryInfo{Op::Div, 11, false};
    case TokenKind::Percent:
        return BinaryInfo{Op::Rem, 11, false};
    default:
        return std::nullopt;
    }
}

}

ExprId Parser::parse_expr() {
    return parse_expr_with(0);
}

ExprId Parser::parse_condition_expr() {
    const StructLiteralScope scope(*this, false);
    return parse_expr_with(0);
}

ExprId Parser::parse_expr_with(int min_precedence) {
    const std::uint32_t start = start_offset();

    const NestingGuard guard(*this);
    if (!guard.ok()) {
        return error_expr(start);
    }

    ExprId lhs = at(TokenKind::DotDot) ? parse_range_prefix() : parse_prefix();

    for (;;) {
        const TokenKind kind = kind_at();

        if (kind == TokenKind::As && cast_precedence >= min_precedence) {
            advance();
            const TypeId type = parse_type();
            lhs = add_expr(start, CastExpr{.operand = lhs, .type = type});
            continue;
        }

        if (kind == TokenKind::DotDot && range_precedence >= min_precedence) {
            advance();
            ExprId upper;
            if (at_expression_start()) {
                upper = parse_expr_with(range_precedence + 1);
            }
            lhs = add_expr(start, RangeExpr{.lower = lhs, .upper = upper});
            continue;
        }

        if (stop_at_greater_ &&
            (kind == TokenKind::Greater || kind == TokenKind::ShiftRight)) {
            return lhs;
        }
        const std::optional<BinaryInfo> info = binary_info(kind);
        if (!info || info->precedence < min_precedence) {
            return lhs;
        }

        advance();
        const int next = info->right_associative ? info->precedence : info->precedence + 1;
        const ExprId rhs = parse_expr_with(next);
        lhs = add_expr(start, BinaryExpr{.op = info->op, .lhs = lhs, .rhs = rhs});
    }
}

ExprId Parser::parse_range_prefix() {
    const std::uint32_t start = start_offset();
    advance();

    ExprId upper;
    if (at_expression_start()) {
        upper = parse_expr_with(range_precedence + 1);
    }

    return add_expr(start, RangeExpr{.lower = ExprId{}, .upper = upper});
}

ExprId Parser::parse_prefix() {
    const std::uint32_t start = start_offset();

    const NestingGuard guard(*this);
    if (!guard.ok()) {
        return error_expr(start);
    }

    UnaryOp op = UnaryOp::Negate;
    switch (kind_at()) {
    case TokenKind::Minus:
        advance();
        break;
    case TokenKind::Bang:
        advance();
        op = UnaryOp::Not;
        break;
    case TokenKind::Tilde:
        advance();
        op = UnaryOp::BitNot;
        break;
    case TokenKind::Star:
        advance();
        op = UnaryOp::Deref;
        break;
    case TokenKind::Amp:
    case TokenKind::AmpAmp:
        eat_amp();
        op = UnaryOp::AddrOf;
        if (at_identifier("raw") && kind_at(1) == TokenKind::Mut) {
            advance();
            advance();
            op = UnaryOp::AddrOfRawMut;
        } else if (eat(TokenKind::Mut)) {
            op = UnaryOp::AddrOfMut;
        }
        break;
    case TokenKind::Try: {
        advance();
        const ExprId operand = parse_prefix();
        return add_expr(start, TryExpr{.operand = operand});
    }
    default: {
        const ExprId primary = parse_primary();
        return parse_postfix(primary, start);
    }
    }

    const ExprId operand = parse_prefix();
    return add_expr(start, UnaryExpr{.op = op, .operand = operand});
}

ExprId Parser::parse_postfix(ExprId base, std::uint32_t start) {
    for (;;) {
        switch (kind_at()) {
        case TokenKind::LeftParen:
            base = parse_call(base, start);
            break;
        case TokenKind::LeftBracket:
            base = parse_index_or_slice(base, start);
            break;
        case TokenKind::Dot:
            if (kind_at(1) == TokenKind::Integer) {
                base = parse_tuple_field(base, start);
                break;
            }
            if (kind_at(1) != TokenKind::Identifier) {
                advance();
                error_expected(parse_error::expected, "field or method name");
                return base;
            }
            base = parse_member(base, start);
            break;
        case TokenKind::LeftBrace:
            if (!allow_struct_literal_ || !is_path_expr(base)) {
                return base;
            }
            base = parse_struct_literal(base, start);
            break;
        default:
            return base;
        }
    }
}

ExprId Parser::parse_member(ExprId receiver, std::uint32_t start) {
    advance();
    const std::uint32_t name_offset = peek().start;
    const base::Symbol name = symbol_of(advance());

    List<TypeId> generics;
    if (at(TokenKind::Less) && at_generic_arguments()) {
        generics = parse_generic_args();
    }

    if (!at(TokenKind::LeftParen)) {
        return add_expr(
            start,
            FieldExpr{.base = receiver, .name = name, .name_offset = name_offset}
        );
    }

    const List<ExprId> args = parse_call_args();
    const ExprId block = parse_trailing_block();
    return add_expr(
        start,
        MethodCallExpr{
            .receiver = receiver,
            .name = name,
            .generics = generics,
            .args = args,
            .block = block,
            .name_offset = name_offset,
        }
    );
}

ExprId Parser::parse_call(ExprId callee, std::uint32_t start) {
    const List<ExprId> args = parse_call_args();
    const ExprId block = parse_trailing_block();
    return add_expr(start, CallExpr{.callee = callee, .args = args, .block = block});
}

List<ExprId> Parser::parse_call_args() {
    expect(TokenKind::LeftParen);
    const StructLiteralScope scope(*this, true);

    Scratch<ExprId> args(buffers_.exprs);
    while (!at(TokenKind::RightParen) && !at(TokenKind::EndOfFile)) {
        args.push(parse_expr());

        if (!eat(TokenKind::Comma)) {
            break;
        }
    }

    expect(TokenKind::RightParen);
    return args.finish(ast_.expr_lists);
}

ExprId Parser::parse_index_or_slice(ExprId base, std::uint32_t start) {
    advance();
    const StructLiteralScope scope(*this, true);

    ExprId lower;
    if (!at(TokenKind::Colon)) {
        lower = parse_expr();
    }

    if (!eat(TokenKind::Colon)) {
        expect(TokenKind::RightBracket);
        return add_expr(start, IndexExpr{.base = base, .index = lower});
    }

    ExprId upper;
    if (!at(TokenKind::RightBracket)) {
        upper = parse_expr();
    }

    expect(TokenKind::RightBracket);
    return add_expr(start, SliceExpr{.base = base, .lower = lower, .upper = upper});
}

ExprId Parser::parse_struct_literal(ExprId path, std::uint32_t start) {
    advance();
    const StructLiteralScope scope(*this, true);

    Scratch<FieldInit> fields(buffers_.field_inits);
    while (!at(TokenKind::RightBrace) && !at(TokenKind::EndOfFile)) {
        const std::uint32_t field_start = start_offset();
        const std::uint32_t name_start = start_offset();
        const base::Symbol name = expect_identifier();
        const base::Span name_span = span_from(name_start);

        ExprId value;
        if (eat(TokenKind::Colon)) {
            value = parse_expr();
        }

        fields.push(
            FieldInit{
                .span = span_from(field_start),
                .name = name,
                .value = value,
                .name_span = name_span,
            }
        );

        if (!eat(TokenKind::Comma)) {
            break;
        }
    }

    expect(TokenKind::RightBrace);
    const List<FieldInit> list = fields.finish(ast_.field_inits);
    return add_expr(start, StructLiteralExpr{.path = path, .fields = list});
}

ExprId Parser::parse_trailing_block() {
    const bool is_move = kind_at(1) == TokenKind::LeftBrace && at_identifier("move");
    if ((!at(TokenKind::LeftBrace) && !is_move) || !allow_struct_literal_) {
        return ExprId{};
    }

    const std::uint32_t start = start_offset();
    if (is_move) {
        advance();
    }
    advance();

    Scratch<base::Symbol> params(buffers_.symbols);
    if (at_block_parameters()) {
        do {
            params.push(symbol_of(advance()));
        } while (eat(TokenKind::Comma));
        expect(TokenKind::FatArrow);
    }
    const List<base::Symbol> list = params.finish(ast_.symbol_lists);

    const StructLiteralScope scope(*this, true);
    const ExprId body = parse_block_body(start, false);
    return add_expr(start, ClosureExpr{.params = list, .body = body, .is_move = is_move});
}

ExprId Parser::parse_primary() {
    const std::uint32_t start = start_offset();

    if (literal_kind(kind_at())) {
        const Literal literal = parse_literal();
        return add_expr(start, LiteralExpr{.literal = literal});
    }

    switch (kind_at()) {
    case TokenKind::Identifier:
        return parse_name();
    case TokenKind::SelfValue:
        advance();
        return add_expr(start, SelfExpr{});
    case TokenKind::LeftParen:
        return parse_parenthesized();
    case TokenKind::LeftBracket:
        return parse_array();
    case TokenKind::LeftBrace:
        return parse_block();
    case TokenKind::Unsafe:
        advance();
        return parse_block(true);
    case TokenKind::If:
        return parse_if();
    case TokenKind::Match:
        return parse_match();
    case TokenKind::While:
        return parse_while(std::nullopt, start);
    case TokenKind::Loop:
        return parse_loop(std::nullopt, start);
    case TokenKind::For:
        return parse_for(std::nullopt, start);
    case TokenKind::Label:
        return parse_labeled();
    case TokenKind::Return:
        return parse_return();
    case TokenKind::Break:
        return parse_break();
    case TokenKind::Continue:
        return parse_continue();
    default:
        error_expected(parse_error::expression, "expression");
        return error_expr(start);
    }
}

ExprId Parser::parse_parenthesized() {
    const std::uint32_t start = start_offset();
    advance();
    const StructLiteralScope scope(*this, true);

    const ExprId inner = parse_expr();
    if (at(TokenKind::Comma)) {
        return parse_tuple_rest(inner, start);
    }

    expect(TokenKind::RightParen);
    return inner;
}

ExprId Parser::parse_array() {
    const std::uint32_t start = start_offset();
    advance();
    const StructLiteralScope scope(*this, true);

    Scratch<ExprId> elements(buffers_.exprs);
    if (!at(TokenKind::RightBracket) && !at(TokenKind::EndOfFile)) {
        const ExprId first = parse_expr();
        if (eat(TokenKind::Semicolon)) {
            const ExprId count = parse_expr();
            expect(TokenKind::RightBracket);
            return add_expr(
                start,
                ArrayExpr{.elements = {}, .value = first, .count = count, .repeat = true}
            );
        }
        elements.push(first);
        while (eat(TokenKind::Comma)) {
            if (at(TokenKind::RightBracket)) {
                break;
            }
            elements.push(parse_expr());
        }
    }

    expect(TokenKind::RightBracket);
    const List<ExprId> list = elements.finish(ast_.expr_lists);
    return add_expr(start, ArrayExpr{.elements = list, .value = {}, .count = {}, .repeat = false});
}

ExprId Parser::parse_name() {
    const std::uint32_t start = start_offset();
    const base::Symbol name = symbol_of(advance());

    List<TypeId> generics;
    if (at(TokenKind::Less) && at_generic_arguments()) {
        generics = parse_generic_args();
    }

    return add_expr(start, NameExpr{.name = name, .generics = generics});
}

bool Parser::at_generic_arguments() const {
    std::size_t depth = 0;

    for (std::size_t i = 0; i < generic_scan_limit; ++i) {
        switch (kind_at(i)) {
        case TokenKind::Less:
            ++depth;
            break;
        case TokenKind::Greater:
            --depth;
            break;
        case TokenKind::ShiftRight:
            if (depth < 2) {
                return false;
            }
            depth -= 2;
            break;
        case TokenKind::Identifier:
        case TokenKind::Dot:
        case TokenKind::Comma:
        case TokenKind::Amp:
        case TokenKind::AmpAmp:
        case TokenKind::Mut:
        case TokenKind::LeftBracket:
        case TokenKind::RightBracket:
        case TokenKind::Integer:
        case TokenKind::Plus:
        case TokenKind::Minus:
        case TokenKind::Star:
        case TokenKind::Slash:
        case TokenKind::Percent:
            break;
        default:
            return false;
        }

        if (depth == 0) {
            const TokenKind after = kind_at(i + 1);
            return after == TokenKind::LeftParen || after == TokenKind::Dot ||
                after == TokenKind::Comma || after == TokenKind::RightParen ||
                after == TokenKind::RightBracket || after == TokenKind::LeftBrace;
        }
    }

    return false;
}

bool Parser::at_block_parameters() const {
    std::size_t i = 0;

    for (;;) {
        if (kind_at(i) != TokenKind::Identifier) {
            return false;
        }

        ++i;
        if (kind_at(i) == TokenKind::FatArrow) {
            return true;
        }

        if (kind_at(i) != TokenKind::Comma) {
            return false;
        }
        ++i;
    }
}

bool Parser::at_expression_start() const {
    switch (kind_at()) {
    case TokenKind::Integer:
    case TokenKind::Float:
    case TokenKind::String:
    case TokenKind::CString:
    case TokenKind::Char:
    case TokenKind::True:
    case TokenKind::False:
    case TokenKind::Null:
    case TokenKind::Identifier:
    case TokenKind::SelfValue:
    case TokenKind::LeftParen:
    case TokenKind::LeftBracket:
    case TokenKind::Minus:
    case TokenKind::Bang:
    case TokenKind::Tilde:
    case TokenKind::Star:
    case TokenKind::Amp:
    case TokenKind::AmpAmp:
    case TokenKind::Try:
    case TokenKind::If:
    case TokenKind::Match:
    case TokenKind::Unsafe:
    case TokenKind::Loop:
    case TokenKind::While:
    case TokenKind::For:
    case TokenKind::Return:
    case TokenKind::Break:
    case TokenKind::Continue:
    case TokenKind::Label:
        return true;
    case TokenKind::LeftBrace:
        return allow_struct_literal_;
    default:
        return false;
    }
}

bool Parser::is_path_expr(ExprId id) const {
    while (const auto* field = std::get_if<FieldExpr>(&ast_.exprs[id].data)) {
        id = field->base;
    }

    return std::holds_alternative<NameExpr>(ast_.exprs[id].data);
}

}
