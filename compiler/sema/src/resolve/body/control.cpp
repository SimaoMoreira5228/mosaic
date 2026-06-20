#include "resolve/item/resolver.hpp"

namespace mosaic::sema {

void Resolver::resolve_if(const front::IfExpr& expr) {
    resolve_expr(expr.condition);

    scope_.push();
    resolve_pattern(expr.pattern);
    resolve_expr(expr.then_branch);
    scope_.pop();

    resolve_expr(expr.else_branch);
}

void Resolver::resolve_while(const front::WhileExpr& expr) {
    resolve_expr(expr.condition);

    scope_.push();
    resolve_pattern(expr.pattern);
    resolve_expr(expr.body);
    scope_.pop();
}

void Resolver::resolve_for(const front::ForExpr& expr) {
    resolve_expr(expr.iterable);

    scope_.push();
    resolve_pattern(expr.pattern);
    resolve_expr(expr.body);
    scope_.pop();
}

void Resolver::resolve_match(const front::MatchExpr& expr) {
    resolve_expr(expr.scrutinee);

    for (const front::MatchArm& arm : ast().match_arms[expr.arms]) {
        scope_.push();
        resolve_pattern(arm.pattern);
        resolve_expr(arm.guard);
        resolve_expr(arm.body);
        scope_.pop();
    }
}

void Resolver::resolve_closure(front::ExprId id, const front::ClosureExpr& expr, base::Span span) {
    scope_.push();
    const auto first = static_cast<std::uint32_t>(scope_.locals().size());

    const auto params = ast().symbol_lists[expr.params];
    for (const base::Symbol param : params) {
        bind_local(param, span, {}, LocalKind::ClosureParam, false);
    }
    if (params.empty()) {
        bind_local(package_.names.it, span, {}, LocalKind::ImplicitIt, false);
    }

    resolve_expr(expr.body);
    scope_.pop();

    out_.closures.push_back(
        ClosureScope{
            .expr = id,
            .first = first,
            .end = static_cast<std::uint32_t>(scope_.locals().size()),
        }
    );
}

}
