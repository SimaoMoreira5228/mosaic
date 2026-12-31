#include <variant>

#include "report/report.hpp"
#include "resolve/item/resolver.hpp"

namespace mosaic::sema {

struct Resolver::ExprVisitor {
    Resolver& resolver;
    front::ExprId id;
    base::Span span;

    void operator()(const front::LiteralExpr&) const {
    }

    void operator()(const front::NameExpr& expr) const {
        resolver.resolve_type_arguments(expr.generics);
        resolver.out_.exprs[id.value] = resolver.resolve_name(expr.name, span, NameMode::Value);
    }

    void operator()(const front::SelfExpr&) const {
        resolver.resolve_self_value(id, span);
    }

    void operator()(const front::UnaryExpr& expr) const {
        resolver.resolve_expr(expr.operand);
    }

    void operator()(const front::BinaryExpr& expr) const {
        resolver.resolve_expr(expr.lhs);
        resolver.resolve_expr(expr.rhs);
    }

    void operator()(const front::CastExpr& expr) const {
        resolver.resolve_expr(expr.operand);
        resolver.resolve_type(expr.type);
    }

    void operator()(const front::CallExpr& expr) const {
        resolver.resolve_expr(expr.callee);
        resolver.resolve_exprs(expr.args);
        resolver.resolve_expr(expr.block);
    }

    void operator()(const front::MethodCallExpr& expr) const {
        resolver.resolve_expr(expr.receiver);
        resolver.resolve_type_arguments(expr.generics);
        resolver.resolve_exprs(expr.args);
        resolver.resolve_expr(expr.block);
        resolver.resolve_member_access(id, expr.receiver, expr.name);
    }

    void operator()(const front::FieldExpr& expr) const {
        resolver.resolve_expr(expr.base);
        resolver.resolve_member_access(id, expr.base, expr.name);
    }

    void operator()(const front::IndexExpr& expr) const {
        resolver.resolve_expr(expr.base);
        resolver.resolve_expr(expr.index);
    }

    void operator()(const front::SliceExpr& expr) const {
        resolver.resolve_expr(expr.base);
        resolver.resolve_expr(expr.lower);
        resolver.resolve_expr(expr.upper);
    }

    void operator()(const front::StructLiteralExpr& expr) const {
        resolver.resolve_struct_literal(id, expr);
    }

    void operator()(const front::TryExpr& expr) const {
        resolver.resolve_expr(expr.operand);
    }

    void operator()(const front::RangeExpr& expr) const {
        resolver.resolve_expr(expr.lower);
        resolver.resolve_expr(expr.upper);
    }

    void operator()(const front::ArrayExpr& expr) const {
        if (expr.repeat) {
            resolver.resolve_expr(expr.value);
            resolver.resolve_expr(expr.count);
            return;
        }
        resolver.resolve_exprs(expr.elements);
    }

    void operator()(const front::BlockExpr& expr) const {
        resolver.resolve_block(expr);
    }

    void operator()(const front::ClosureExpr& expr) const {
        resolver.resolve_closure(id, expr, span);
    }

    void operator()(const front::IfExpr& expr) const {
        resolver.resolve_if(expr);
    }

    void operator()(const front::MatchExpr& expr) const {
        resolver.resolve_match(expr);
    }

    void operator()(const front::LoopExpr& expr) const {
        resolver.resolve_expr(expr.body);
    }

    void operator()(const front::WhileExpr& expr) const {
        resolver.resolve_while(expr);
    }

    void operator()(const front::ForExpr& expr) const {
        resolver.resolve_for(expr);
    }

    void operator()(const front::ReturnExpr& expr) const {
        resolver.resolve_expr(expr.value);
    }

    void operator()(const front::BreakExpr& expr) const {
        resolver.resolve_expr(expr.value);
    }

    void operator()(const front::ContinueExpr&) const {
    }

    void operator()(const front::ErrorExpr&) const {
    }
};

void Resolver::resolve_expr(front::ExprId id) {
    if (!id.valid()) {
        return;
    }

    const DepthGuard guard(*this);
    const front::Expr& expr = ast().exprs[id];
    if (!guard.ok()) {
        report_depth(expr.span);
        return;
    }

    std::visit(ExprVisitor{.resolver = *this, .id = id, .span = expr.span}, expr.data);
}

void Resolver::resolve_exprs(front::List<front::ExprId> exprs) {
    for (const front::ExprId id : ast().expr_lists[exprs]) {
        resolve_expr(id);
    }
}

void Resolver::resolve_self_value(front::ExprId id, base::Span span) {
    const std::uint32_t local = scope_.lookup(package_.names.self_value);
    if (local == Resolution::none) {
        error(resolve_error::unresolved, span, "`self` is not available in this function");
        return;
    }

    out_.exprs[id.value] = Resolution{.kind = ResKind::Local, .id = local};
}

void Resolver::resolve_member_access(front::ExprId id, front::ExprId base, base::Symbol name) {
    if (!base.valid()) {
        return;
    }

    const base::Span span = ast().exprs[id].span;
    out_.exprs[id.value] = resolve_member(out_.of(base), name, span);
}

void Resolver::resolve_struct_literal(front::ExprId id, const front::StructLiteralExpr& literal) {
    resolve_expr(literal.path);
    if (literal.path.valid()) {
        check_constructor_kind(out_.of(literal.path), ast().exprs[id].span);
    }

    const auto fields = ast().field_inits[literal.fields];
    for (std::uint32_t i = 0; i < fields.size(); ++i) {
        if (fields[i].value.valid()) {
            resolve_expr(fields[i].value);
            continue;
        }

        const Resolution shorthand = resolve_name(fields[i].name, fields[i].span, NameMode::Value);
        out_.field_inits[literal.fields.start + i] = shorthand;
    }
}

}
