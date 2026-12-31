#include <format>
#include <variant>

#include "check/body/checker.hpp"
#include "types/core/errors.hpp"

namespace mosaic::sema {

namespace {

bool default_builtin(std::string_view name) {
    return name == "src_file" || name == "src_line" || name == "src_func" || name == "target_os" ||
        name == "target_arch" || name == "target_libc" || name == "target_triple";
}

bool numeric_literal(const front::Literal& literal) {
    return literal.kind == front::LiteralKind::Integer || literal.kind == front::LiteralKind::Float;
}

}

bool BodyChecker::supported_default_expr(front::ExprId id) const {
    if (!id.valid()) {
        return false;
    }

    const front::ExprData& data = ast().exprs[id].data;
    if (std::holds_alternative<front::LiteralExpr>(data)) {
        return true;
    }

    if (const auto* unary = std::get_if<front::UnaryExpr>(&data)) {
        if (unary->op != front::UnaryOp::Negate || !unary->operand.valid()) {
            return false;
        }
        const auto* literal = std::get_if<front::LiteralExpr>(&ast().exprs[unary->operand].data);
        return literal != nullptr && numeric_literal(literal->literal);
    }

    if (std::holds_alternative<front::NameExpr>(data)) {
        const Resolution& resolution = res_.of(id);
        if (resolution.kind != ResKind::Item) {
            return false;
        }
        const Def& def = package_.defs[DefId{resolution.id}];
        return def.kind == DefKind::Const;
    }

    if (const auto* call = std::get_if<front::CallExpr>(&data)) {
        if (call->block.valid() || !call->args.empty()) {
            return false;
        }
        if (!std::holds_alternative<front::NameExpr>(ast().exprs[call->callee].data)) {
            return false;
        }
        const Resolution& callee = res_.of(call->callee);
        if (callee.kind != ResKind::Builtin) {
            return false;
        }
        const Def& def = package_.defs[DefId{callee.id}];
        if (builtin_kind(def) != BuiltinKind::Function) {
            return false;
        }
        return default_builtin(text(def.name));
    }

    return false;
}

void BodyChecker::check_param_defaults(const FnSig& sig, const front::FnItem& fn) {
    const auto params = ast().params[fn.params];
    const auto types = ctx_.typed.types.args(sig.type);

    for (std::size_t i = 0; i < params.size() && i < types.size(); ++i) {
        const front::ExprId value = params[i].default_value;
        if (!value.valid()) {
            continue;
        }

        const TypeRef actual = check_expr(value);
        static_cast<void>(coerce(actual, types[i], span_of(value)));
        if (!supported_default_expr(value)) {
            error(
                type_error::default_arg,
                span_of(value),
                "a default argument must be a literal, constant, or call-site builtin"
            );
        }
    }
}

}
