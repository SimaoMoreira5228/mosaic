#include "print/printer.hpp"

#include <type_traits>

namespace mosaic::fmt {

using front::BinaryOp;
using front::TokenKind;

namespace {

constexpr std::uint8_t link_breakable = 1;
constexpr std::uint8_t link_method = 2;

int precedence(BinaryOp op) {
    switch (op) {
    case BinaryOp::Or:
        return 3;
    case BinaryOp::And:
        return 4;
    case BinaryOp::Eq:
    case BinaryOp::Ne:
    case BinaryOp::Lt:
    case BinaryOp::Gt:
    case BinaryOp::Le:
    case BinaryOp::Ge:
        return 5;
    case BinaryOp::BitOr:
        return 6;
    case BinaryOp::BitXor:
        return 7;
    case BinaryOp::BitAnd:
        return 8;
    case BinaryOp::Shl:
    case BinaryOp::Shr:
        return 9;
    case BinaryOp::Add:
    case BinaryOp::Sub:
        return 10;
    case BinaryOp::Mul:
    case BinaryOp::Div:
    case BinaryOp::Rem:
        return 11;
    default:
        return 1;
    }
}

bool is_assignment(BinaryOp op) {
    return precedence(op) == 1;
}

}

bool Printer::is_spine_expr(const front::Expr& expr) const {
    if (const auto* range = std::get_if<front::RangeExpr>(&expr.data)) {
        return range->lower.valid();
    }

    if (is_tuple_literal(expr)) {
        return false;
    }

    return std::holds_alternative<front::BinaryExpr>(expr.data) ||
        std::holds_alternative<front::CastExpr>(expr.data) ||
        std::holds_alternative<front::CallExpr>(expr.data) ||
        std::holds_alternative<front::MethodCallExpr>(expr.data) ||
        std::holds_alternative<front::FieldExpr>(expr.data) ||
        std::holds_alternative<front::IndexExpr>(expr.data) ||
        std::holds_alternative<front::SliceExpr>(expr.data) ||
        std::holds_alternative<front::StructLiteralExpr>(expr.data);
}

front::ExprId Printer::spine_child(const front::Expr& expr) const {
    return std::visit(
        [](const auto& node) -> front::ExprId {
            using Node = std::decay_t<decltype(node)>;
            if constexpr (std::is_same_v<Node, front::BinaryExpr>) {
                return node.lhs;
            } else if constexpr (std::is_same_v<Node, front::CastExpr>) {
                return node.operand;
            } else if constexpr (std::is_same_v<Node, front::RangeExpr>) {
                return node.lower;
            } else if constexpr (std::is_same_v<Node, front::CallExpr>) {
                return node.callee;
            } else if constexpr (std::is_same_v<Node, front::MethodCallExpr>) {
                return node.receiver;
            } else if constexpr (requires { node.base; }) {
                return node.base;
            } else if constexpr (std::is_same_v<Node, front::StructLiteralExpr>) {
                return node.path;
            } else {
                return front::ExprId{};
            }
        },
        expr.data
    );
}

DocId Printer::print_spine(front::ExprId id, bool open_top) {
    const std::size_t base = spine_.size();

    front::ExprId current = id;
    front::ExprId root;
    for (;;) {
        spine_.push_back(current);

        const front::Expr& expr = ast_.exprs[current];
        const front::ExprId child = spine_child(expr);
        const front::Expr& inner = ast_.exprs[child];
        if (!is_spine_expr(inner) || inner.span.start != expr.span.start) {
            root = child;
            break;
        }
        current = child;
    }

    DocId doc = print_expr(root);
    bool open = false;

    std::size_t end = spine_.size();
    while (end > base) {
        const front::Expr& node = ast_.exprs[spine_[end - 1]];
        std::size_t begin = end - 1;
        open = false;

        if (const auto* binary = std::get_if<front::BinaryExpr>(&node.data)) {
            if (is_assignment(binary->op)) {
                doc = fold_assign(doc, *binary);
            } else {
                const int level = precedence(binary->op);
                while (begin > base && spine_binary_level(spine_[begin - 1]) == level) {
                    --begin;
                }
                open = open_top && begin == base;
                doc = fold_binary(doc, begin, end, open);
            }
        } else if (const auto* cast = std::get_if<front::CastExpr>(&node.data)) {
            const std::size_t mark = arena_.mark();
            arena_.push(doc);
            arena_.push(space());
            arena_.push(cursor_.take(TokenKind::As));
            arena_.push(space());
            arena_.push(print_type(cast->type));
            doc = arena_.concat_from(mark);
        } else if (const auto* range = std::get_if<front::RangeExpr>(&node.data)) {
            const std::size_t mark = arena_.mark();
            arena_.push(doc);
            arena_.push(cursor_.take(TokenKind::DotDot));
            if (range->upper.valid()) {
                arena_.push(print_expr(range->upper));
            }
            doc = arena_.concat_from(mark);
        } else {
            while (begin > base && is_postfix(ast_.exprs[spine_[begin - 1]])) {
                --begin;
            }
            doc = fold_postfix(doc, begin, end);
        }

        end = begin;
    }

    spine_.resize(base);
    open_chain_ = open;
    return doc;
}

int Printer::spine_binary_level(front::ExprId id) const {
    const auto* binary = std::get_if<front::BinaryExpr>(&ast_.exprs[id].data);
    if (binary == nullptr || is_assignment(binary->op)) {
        return 0;
    }
    return precedence(binary->op);
}

bool Printer::is_postfix(const front::Expr& expr) const {
    return std::holds_alternative<front::CallExpr>(expr.data) ||
        std::holds_alternative<front::MethodCallExpr>(expr.data) ||
        std::holds_alternative<front::FieldExpr>(expr.data) ||
        std::holds_alternative<front::IndexExpr>(expr.data) ||
        std::holds_alternative<front::SliceExpr>(expr.data) ||
        std::holds_alternative<front::StructLiteralExpr>(expr.data);
}

DocId Printer::fold_assign(DocId base, const front::BinaryExpr& node) {
    const std::size_t mark = arena_.mark();
    arena_.push(base);
    arena_.push(space());
    arena_.push(cursor_.take_any());
    arena_.push(space());
    arena_.push(print_value(node.rhs));
    return arena_.concat_from(mark);
}

DocId Printer::fold_binary(DocId base, std::size_t begin, std::size_t end, bool open) {
    const std::size_t mark = arena_.mark();

    for (std::size_t i = end; i > begin; --i) {
        const auto& node = std::get<front::BinaryExpr>(ast_.exprs[spine_[i - 1]].data);
        arena_.push(arena_.line());
        arena_.push(cursor_.take_any());
        arena_.push(space());
        arena_.push(print_expr(node.rhs));
    }

    const DocId parts = arena_.concat_from(mark);
    const DocId chain = arena_.concat({base, arena_.indent(parts)});
    return open ? chain : arena_.group(chain);
}

DocId Printer::bracketed(DocId open, DocId inner, DocId close) {
    return arena_.group(arena_.concat(
        {open, arena_.indent(arena_.concat({arena_.soft_line(), inner})), arena_.soft_line(), close}
    ));
}

DocId Printer::postfix_link(const front::Expr& expr, std::uint8_t& flags) {
    flags = 0;
    const std::size_t mark = arena_.mark();

    if (const auto* field = std::get_if<front::FieldExpr>(&expr.data)) {
        flags = link_breakable;

        arena_.push(cursor_.take(TokenKind::Dot));
        const bool numeric = text_[field->name_offset] >= '0' && text_[field->name_offset] <= '9';
        arena_.push(numeric ? cursor_.take_any() : cursor_.take(TokenKind::Identifier));
    } else if (const auto* method = std::get_if<front::MethodCallExpr>(&expr.data)) {
        flags = link_breakable | link_method;
        arena_.push(cursor_.take(TokenKind::Dot));
        arena_.push(cursor_.take(TokenKind::Identifier));
        if (cursor_.at(TokenKind::Less)) {
            arena_.push(print_generic_args(method->generics));
        }
        arena_.push(print_call_args(method->args));
        arena_.push(print_trailing_block(method->block));
    } else if (const auto* call = std::get_if<front::CallExpr>(&expr.data)) {
        arena_.push(print_call_args(call->args));
        arena_.push(print_trailing_block(call->block));
    } else if (const auto* index = std::get_if<front::IndexExpr>(&expr.data)) {
        const DocId open = cursor_.take(TokenKind::LeftBracket);
        const DocId inner = print_expr(index->index);
        arena_.push(bracketed(open, inner, cursor_.take(TokenKind::RightBracket)));
    } else if (const auto* slice = std::get_if<front::SliceExpr>(&expr.data)) {
        const DocId open = cursor_.take(TokenKind::LeftBracket);
        const std::size_t inner_mark = arena_.mark();
        if (slice->lower.valid()) {
            arena_.push(print_expr(slice->lower));
        }
        arena_.push(cursor_.take(TokenKind::Colon));
        if (slice->upper.valid()) {
            arena_.push(print_expr(slice->upper));
        }
        const DocId inner = arena_.concat_from(inner_mark);
        arena_.push(bracketed(open, inner, cursor_.take(TokenKind::RightBracket)));
    } else if (const auto* literal = std::get_if<front::StructLiteralExpr>(&expr.data)) {
        arena_.push(space());
        arena_.push(print_struct_literal_fields(literal->fields));
    }
    return arena_.concat_from(mark);
}

DocId Printer::fold_postfix(DocId base, std::size_t begin, std::size_t end) {
    const std::size_t link_base = link_docs_.size();
    std::size_t methods = 0;

    for (std::size_t i = end; i > begin; --i) {
        std::uint8_t flags = 0;
        const DocId link = postfix_link(ast_.exprs[spine_[i - 1]], flags);
        link_docs_.push_back(link);
        link_flags_.push_back(flags);
        if ((flags & link_method) != 0) {
            ++methods;
        }
    }

    const std::size_t count = link_docs_.size() - link_base;
    const std::size_t mark = arena_.mark();
    arena_.push(base);

    if (methods < 2) {
        for (std::size_t i = 0; i < count; ++i) {
            arena_.push(link_docs_[link_base + i]);
        }
        link_docs_.resize(link_base);
        link_flags_.resize(link_base);
        return arena_.concat_from(mark);
    }

    std::size_t first_method = 0;
    while ((link_flags_[link_base + first_method] & link_method) == 0) {
        arena_.push(link_docs_[link_base + first_method]);
        ++first_method;
    }

    const DocId head = arena_.concat_from(mark);

    const std::size_t rest_mark = arena_.mark();
    for (std::size_t i = first_method; i < count; ++i) {
        if ((link_flags_[link_base + i] & link_breakable) != 0) {
            arena_.push(arena_.soft_line());
        }
        arena_.push(link_docs_[link_base + i]);
    }
    const DocId rest = arena_.concat_from(rest_mark);

    link_docs_.resize(link_base);
    link_flags_.resize(link_base);
    return arena_.group(arena_.concat({head, arena_.indent(rest)}));
}

}
