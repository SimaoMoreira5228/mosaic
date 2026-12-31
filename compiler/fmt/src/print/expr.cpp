#include "print/printer.hpp"

#include <type_traits>

namespace mosaic::fmt {

using front::TokenKind;

DocId Printer::print_expr(front::ExprId id) {
    return print_expr_with(id, false);
}

DocId Printer::print_value(front::ExprId id) {
    if (!cursor_.has_leading_comments()) {
        return print_expr(id);
    }
    return arena_.indent(print_expr(id));
}

DocId Printer::print_expr_with(front::ExprId id, bool open_top) {
    const std::size_t wrappers = cursor_.count_open_parens(ast_.exprs[id].span.start);
    if (wrappers == 0) {
        return print_expr_core(id, open_top);
    }

    const DocId doc = print_wrapped(id, wrappers);
    open_chain_ = false;
    return doc;
}

DocId Printer::print_wrapped(front::ExprId id, std::size_t wrappers) {
    if (wrappers == 0) {
        return print_expr_core(id, false);
    }

    const DocId open = cursor_.take(TokenKind::LeftParen);
    const DocId inner = print_wrapped(id, wrappers - 1);
    const DocId close = cursor_.take(TokenKind::RightParen);

    return arena_.group(arena_.concat(
        {open, arena_.indent(arena_.concat({arena_.soft_line(), inner})), arena_.soft_line(), close}
    ));
}

DocId Printer::print_expr_core(front::ExprId id, bool open_top) {
    if (is_spine_expr(ast_.exprs[id])) {
        return print_spine(id, open_top);
    }

    const DocId doc = print_leaf(id);
    open_chain_ = false;
    return doc;
}

DocId Printer::print_leaf(front::ExprId id) {
    const front::Expr& expr = ast_.exprs[id];

    return std::visit(
        [&](const auto& node) -> DocId {
            using Node = std::decay_t<decltype(node)>;
            if constexpr (std::is_same_v<Node, front::LiteralExpr>) {
                return cursor_.take_any();
            } else if constexpr (std::is_same_v<Node, front::NameExpr>) {
                return print_name(node);
            } else if constexpr (std::is_same_v<Node, front::SelfExpr>) {
                return cursor_.take(TokenKind::SelfValue);
            } else if constexpr (std::is_same_v<Node, front::UnaryExpr>) {
                return print_unary(node);
            } else if constexpr (std::is_same_v<Node, front::TryExpr>) {
                const std::size_t mark = arena_.mark();
                arena_.push(cursor_.take(TokenKind::Try));
                arena_.push(space());
                arena_.push(print_expr(node.operand));
                return arena_.concat_from(mark);
            } else if constexpr (std::is_same_v<Node, front::RangeExpr>) {
                const std::size_t mark = arena_.mark();
                arena_.push(cursor_.take(TokenKind::DotDot));
                if (node.upper.valid()) {
                    arena_.push(print_expr(node.upper));
                }
                return arena_.concat_from(mark);
            } else if constexpr (std::is_same_v<Node, front::ArrayExpr>) {
                return print_array(node);
            } else if constexpr (std::is_same_v<Node, front::StructLiteralExpr>) {
                return print_tuple_literal(node);
            } else if constexpr (std::is_same_v<Node, front::BlockExpr>) {
                return print_block(id, BlockStyle::Preserved);
            } else if constexpr (std::is_same_v<Node, front::ClosureExpr>) {
                return print_closure(id);
            } else if constexpr (
                std::is_same_v<Node, front::IfExpr> || std::is_same_v<Node, front::MatchExpr> ||
                std::is_same_v<Node, front::LoopExpr> || std::is_same_v<Node, front::WhileExpr> ||
                std::is_same_v<Node, front::ForExpr>
            ) {
                return print_control(id);
            } else if constexpr (
                std::is_same_v<Node, front::ReturnExpr> || std::is_same_v<Node, front::BreakExpr> ||
                std::is_same_v<Node, front::ContinueExpr>
            ) {
                return print_jump(expr);
            } else {
                return arena_.nil();
            }
        },
        expr.data
    );
}

DocId Printer::print_name(const front::NameExpr& node) {
    const std::size_t mark = arena_.mark();
    arena_.push(cursor_.take(TokenKind::Identifier));

    const bool has_generics = !node.generics.empty() ||
        (cursor_.at(TokenKind::Less) && cursor_.kind(1) == TokenKind::Greater);
    if (has_generics) {
        arena_.push(print_generic_args(node.generics));
    }
    return arena_.concat_from(mark);
}

DocId Printer::print_unary(const front::UnaryExpr& node) {
    const std::size_t mark = arena_.mark();

    switch (node.op) {
    case front::UnaryOp::Negate:
        arena_.push(cursor_.take(TokenKind::Minus));
        break;
    case front::UnaryOp::Not:
        arena_.push(cursor_.take(TokenKind::Bang));
        break;
    case front::UnaryOp::BitNot:
        arena_.push(cursor_.take(TokenKind::Tilde));
        break;
    case front::UnaryOp::Deref:
        arena_.push(cursor_.take(TokenKind::Star));
        break;
    case front::UnaryOp::AddrOf:
        arena_.push(cursor_.take_ampersand());
        break;
    case front::UnaryOp::AddrOfMut:
        arena_.push(cursor_.take_ampersand());
        arena_.push(cursor_.take(TokenKind::Mut));
        arena_.push(space());
        break;
    case front::UnaryOp::AddrOfRawMut:
        arena_.push(cursor_.take_ampersand());
        arena_.push(cursor_.take(TokenKind::Identifier));
        arena_.push(space());
        arena_.push(cursor_.take(TokenKind::Mut));
        arena_.push(space());
        break;
    }

    arena_.push(print_expr(node.operand));
    return arena_.concat_from(mark);
}

DocId Printer::print_array(const front::ArrayExpr& node) {
    if (node.repeat) {
        const std::size_t mark = arena_.mark();
        arena_.push(cursor_.take(TokenKind::LeftBracket));
        arena_.push(print_expr(node.value));
        arena_.push(cursor_.take(TokenKind::Semicolon));
        arena_.push(space());
        arena_.push(print_expr(node.count));
        arena_.push(cursor_.take(TokenKind::RightBracket));
        return arena_.concat_from(mark);
    }
    const auto elements = ast_.expr_lists[node.elements];

    return print_list(
        ListSpec{
            .open = TokenKind::LeftBracket,
            .close = TokenKind::RightBracket,
            .shape = ListShape::Tight,
            .count = elements.size(),
        },
        [&](std::size_t index) {
            return print_expr(elements[index]);
        }
    );
}

DocId Printer::print_tuple_literal(const front::StructLiteralExpr& node) {
    const auto fields = ast_.field_inits[node.fields];

    return print_list(
        ListSpec{
            .open = TokenKind::LeftParen,
            .close = TokenKind::RightParen,
            .shape = ListShape::Tight,
            .count = fields.size(),
        },
        [&](std::size_t index) {
            return print_expr(fields[index].value);
        }
    );
}

bool Printer::is_tuple_literal(const front::Expr& expr) const {
    return std::holds_alternative<front::StructLiteralExpr>(expr.data) &&
        starts_with_paren(expr.span);
}

DocId Printer::print_call_args(front::List<front::ExprId> args) {
    const auto list = ast_.expr_lists[args];

    return print_list(
        ListSpec{
            .open = TokenKind::LeftParen,
            .close = TokenKind::RightParen,
            .shape = ListShape::Tight,
            .count = list.size(),
        },
        [&](std::size_t index) {
            return print_expr(list[index]);
        }
    );
}

DocId Printer::print_struct_literal_fields(front::List<front::FieldInit> fields) {
    const auto list = ast_.field_inits[fields];

    return print_list(
        ListSpec{
            .open = TokenKind::LeftBrace,
            .close = TokenKind::RightBrace,
            .shape = ListShape::Spaced,
            .count = list.size(),
        },
        [&](std::size_t index) {
            const std::size_t mark = arena_.mark();
            arena_.push(cursor_.take(TokenKind::Identifier));

            if (list[index].value.valid()) {
                arena_.push(cursor_.take(TokenKind::Colon));
                arena_.push(space());
                arena_.push(print_expr(list[index].value));
            }
            return arena_.concat_from(mark);
        }
    );
}

DocId Printer::print_trailing_block(front::ExprId block) {
    if (!block.valid()) {
        return arena_.nil();
    }

    return concat2(space(), print_closure(block));
}

}
