#include "types/lower/const_eval.hpp"

#include <variant>

namespace mosaic::sema {

namespace {

std::optional<std::uint64_t> apply(front::BinaryOp op, std::uint64_t lhs, std::uint64_t rhs) {
    switch (op) {
    case front::BinaryOp::Add:
        return lhs + rhs;
    case front::BinaryOp::Sub:
        if (rhs > lhs) {
            return std::nullopt;
        }
        return lhs - rhs;
    case front::BinaryOp::Mul:
        return lhs * rhs;
    case front::BinaryOp::Div:
        if (rhs == 0) {
            return std::nullopt;
        }
        return lhs / rhs;
    case front::BinaryOp::Rem:
        if (rhs == 0) {
            return std::nullopt;
        }
        return lhs % rhs;
    case front::BinaryOp::Shl:
        if (rhs >= 64) {
            return std::nullopt;
        }
        return lhs << rhs;
    case front::BinaryOp::Shr:
        if (rhs >= 64) {
            return std::nullopt;
        }
        return lhs >> rhs;
    default:
        return std::nullopt;
    }
}

}

std::optional<std::uint64_t> ConstEval::eval(std::uint32_t unit, front::ExprId expr) const {
    return run(unit, expr, 0);
}

std::optional<std::uint64_t>
ConstEval::run(std::uint32_t unit, front::ExprId expr, std::size_t depth) const {
    if (!expr.valid() || depth >= max_const_depth) {
        return std::nullopt;
    }

    const front::Ast& ast = resolved_.package.ast(unit);
    const front::ExprData& data = ast.exprs[expr].data;

    if (const auto* literal = std::get_if<front::LiteralExpr>(&data)) {
        if (literal->literal.kind != front::LiteralKind::Integer) {
            return std::nullopt;
        }
        return literal->literal.integer();
    }

    if (const auto* binary = std::get_if<front::BinaryExpr>(&data)) {
        const auto lhs = run(unit, binary->lhs, depth + 1);
        const auto rhs = run(unit, binary->rhs, depth + 1);
        if (!lhs || !rhs) {
            return std::nullopt;
        }
        return apply(binary->op, *lhs, *rhs);
    }

    if (const auto* cast = std::get_if<front::CastExpr>(&data)) {
        return run(unit, cast->operand, depth + 1);
    }

    if (std::holds_alternative<front::NameExpr>(data)) {
        const Resolution& resolution = resolved_.units[unit].of(expr);
        if (resolution.kind != ResKind::Item) {
            return std::nullopt;
        }

        const Def& def = resolved_.package.defs[DefId{resolution.id}];
        if (def.kind != DefKind::Const) {
            return std::nullopt;
        }

        const front::Ast& owner = resolved_.package.ast(def.unit);
        const auto& item = std::get<front::ConstItem>(owner.items[def.item].data);
        return run(def.unit, item.value, depth + 1);
    }

    return std::nullopt;
}

}
