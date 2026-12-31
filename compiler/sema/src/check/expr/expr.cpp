#include <format>
#include <variant>

#include "check/body/checker.hpp"
#include "types/core/errors.hpp"

namespace mosaic::sema {

namespace {

TypeKind suffix_kind(front::LiteralSuffix suffix) {
    switch (suffix) {
    case front::LiteralSuffix::I8:
        return TypeKind::I8;
    case front::LiteralSuffix::I16:
        return TypeKind::I16;
    case front::LiteralSuffix::I32:
        return TypeKind::I32;
    case front::LiteralSuffix::I64:
        return TypeKind::I64;
    case front::LiteralSuffix::Isize:
        return TypeKind::Isize;
    case front::LiteralSuffix::U8:
        return TypeKind::U8;
    case front::LiteralSuffix::U16:
        return TypeKind::U16;
    case front::LiteralSuffix::U32:
        return TypeKind::U32;
    case front::LiteralSuffix::U64:
        return TypeKind::U64;
    case front::LiteralSuffix::Usize:
        return TypeKind::Usize;
    case front::LiteralSuffix::F32:
        return TypeKind::F32;
    case front::LiteralSuffix::F64:
        return TypeKind::F64;
    case front::LiteralSuffix::None:
        break;
    }
    return TypeKind::Error;
}

}

struct BodyChecker::ExprVisitor {
    BodyChecker& checker;
    front::ExprId id;
    base::Span span;

    TypeRef operator()(const front::LiteralExpr& expr) const {
        return checker.check_literal(id, expr.literal);
    }

    TypeRef operator()(const front::NameExpr& expr) const {
        return checker.check_name(id, expr);
    }

    TypeRef operator()(const front::SelfExpr&) const {
        return checker.check_self(id);
    }

    TypeRef operator()(const front::UnaryExpr& expr) const {
        return checker.check_unary(id, expr);
    }

    TypeRef operator()(const front::BinaryExpr& expr) const {
        return checker.check_binary(id, expr);
    }

    TypeRef operator()(const front::CastExpr& expr) const {
        return checker.check_cast(expr);
    }

    TypeRef operator()(const front::CallExpr& expr) const {
        return checker.check_call(id, expr);
    }

    TypeRef operator()(const front::MethodCallExpr& expr) const {
        return checker.check_method_call(id, expr);
    }

    TypeRef operator()(const front::FieldExpr& expr) const {
        return checker.check_field(id, expr);
    }

    TypeRef operator()(const front::IndexExpr& expr) const {
        return checker.check_index(id, expr);
    }

    TypeRef operator()(const front::SliceExpr& expr) const {
        return checker.check_slice(id, expr);
    }

    TypeRef operator()(const front::StructLiteralExpr& expr) const {
        return checker.check_struct_literal(id, expr);
    }

    TypeRef operator()(const front::TryExpr& expr) const {
        return checker.check_try(id, expr, span);
    }

    TypeRef operator()(const front::RangeExpr& expr) const {
        return checker.check_range(expr);
    }

    TypeRef operator()(const front::ArrayExpr& expr) const {
        return checker.check_array(expr);
    }

    TypeRef operator()(const front::BlockExpr& expr) const {
        return checker.check_block(expr);
    }

    TypeRef operator()(const front::ClosureExpr& expr) const {
        return checker.check_closure(id, expr);
    }

    TypeRef operator()(const front::IfExpr& expr) const {
        return checker.check_if(expr);
    }

    TypeRef operator()(const front::MatchExpr& expr) const {
        return checker.check_match(id, expr);
    }

    TypeRef operator()(const front::LoopExpr& expr) const {
        return checker.check_loop(expr);
    }

    TypeRef operator()(const front::WhileExpr& expr) const {
        return checker.check_while(expr);
    }

    TypeRef operator()(const front::ForExpr& expr) const {
        return checker.check_for(id, expr);
    }

    TypeRef operator()(const front::ReturnExpr& expr) const {
        return checker.check_return(expr, span);
    }

    TypeRef operator()(const front::BreakExpr& expr) const {
        return checker.check_break(expr, span);
    }

    TypeRef operator()(const front::ContinueExpr& expr) const {
        return checker.check_continue(expr, span);
    }

    TypeRef operator()(const front::ErrorExpr&) const {
        return primitive(TypeKind::Error);
    }
};

TypeRef BodyChecker::check_expr(front::ExprId id) {
    const DepthGuard guard(*this);
    const front::Expr& expr = ast().exprs[id];

    if (!guard.ok()) {
        if (!depth_reported_) {
            depth_reported_ = true;
            error(type_error::depth, expr.span, "expression nesting is too deep to check");
        }
        return primitive(TypeKind::Error);
    }

    const TypeRef type = std::visit(ExprVisitor{*this, id, expr.span}, expr.data);
    record(id, type);
    return type;
}

void BodyChecker::record(front::ExprId id, TypeRef type) {
    out_.exprs[id.value] = type;
    touched_exprs_.push_back(id);
}

TypeRef BodyChecker::check_literal(front::ExprId id, const front::Literal& literal) {
    return literal_type(literal, false, span_of(id));
}

TypeRef BodyChecker::literal_type(const front::Literal& literal, bool negated, base::Span span) {
    switch (literal.kind) {
    case front::LiteralKind::Integer: {
        const bool suffixed = literal.suffix != front::LiteralSuffix::None;
        const TypeRef type =
            suffixed ? primitive(suffix_kind(literal.suffix)) : infer_.fresh(VarKind::Int);

        literals_.push_back(
            LiteralCheck{
                .type = type,
                .value = literal.integer(),
                .negated = negated,
                .span = span,
            }
        );
        return type;
    }
    case front::LiteralKind::Float: {
        const bool suffixed = literal.suffix != front::LiteralSuffix::None;
        return suffixed ? primitive(suffix_kind(literal.suffix)) : infer_.fresh(VarKind::Float);
    }
    case front::LiteralKind::String:
        return primitive(TypeKind::StringView);
    case front::LiteralKind::CString:
        return primitive(TypeKind::CStringView);
    case front::LiteralKind::Char:
        return primitive(TypeKind::Char);
    case front::LiteralKind::True:
    case front::LiteralKind::False:
        return primitive(TypeKind::Bool);
    case front::LiteralKind::Null:
        return types_.raw(fresh());
    }
    return primitive(TypeKind::Error);
}

TypeRef BodyChecker::check_name(front::ExprId id, const front::NameExpr& expr) {
    return value_of(res_.of(id), span_of(id), expr.generics);
}

TypeRef BodyChecker::check_self(front::ExprId id) {
    const Resolution& resolution = res_.of(id);
    if (resolution.kind != ResKind::Local || !locals_[resolution.id].valid()) {
        return primitive(TypeKind::Error);
    }

    note_capture(resolution.id, false);
    return locals_[resolution.id];
}

TypeRef BodyChecker::check_block(const front::BlockExpr& block) {
    unsafe_depth_ += block.is_unsafe ? 1 : 0;

    bool diverges = false;
    for (const front::StmtId stmt : ast().stmt_lists[block.statements]) {
        check_stmt(stmt, diverges);
    }

    TypeRef result = primitive(diverges ? TypeKind::Never : TypeKind::Void);
    if (block.tail.valid()) {
        result = check_expr(block.tail);
    }

    unsafe_depth_ -= block.is_unsafe ? 1 : 0;
    return result;
}

void BodyChecker::check_stmt(front::StmtId id, bool& diverges) {
    const front::Stmt& stmt = ast().stmts[id];

    if (const auto* let = std::get_if<front::LetStmt>(&stmt.data)) {
        check_let(*let);
        return;
    }

    if (const auto* defer = std::get_if<front::DeferStmt>(&stmt.data)) {
        if (defer->body.valid()) {
            static_cast<void>(check_expr(defer->body));
        }
        return;
    }

    const auto* expr = std::get_if<front::ExprStmt>(&stmt.data);
    if (expr == nullptr || !expr->expr.valid()) {
        return;
    }

    const TypeRef type = check_expr(expr->expr);
    if (kind(type) == TypeKind::Never) {
        diverges = true;
        return;
    }

    const front::ExprData& data = ast().exprs[expr->expr].data;
    const bool is_call = std::holds_alternative<front::CallExpr>(data) ||
        std::holds_alternative<front::MethodCallExpr>(data);
    const TypeRef resolved = infer_.resolve(type);
    const bool is_result = types_.kind(resolved) == TypeKind::Adt &&
        types_.adt_def(resolved) == ctx_.typed.prelude.result;

    if (is_call && is_result) {
        warning(
            type_error::unused_result,
            span_of(expr->expr),
            "unused `Result`; handle it with `try`, `match`, or bind it to a variable"
        );
        return;
    }

    if (is_call && kind(resolved) != TypeKind::Void && kind(resolved) != TypeKind::Never) {
        DefId callee;
        if (const auto* call = std::get_if<front::CallExpr>(&data)) {
            const Resolution& resolution = res_.of(call->callee);
            if (resolution.kind == ResKind::Item || resolution.kind == ResKind::Builtin) {
                callee = DefId{resolution.id};
            }
        } else if (std::holds_alternative<front::MethodCallExpr>(data)) {
            const Resolution& resolution = res_.of(expr->expr);
            if (resolution.kind == ResKind::Item) {
                callee = DefId{resolution.id};
            } else if (expr->expr.value < out_.methods.size()) {
                callee = out_.methods[expr->expr.value];
            }
        }

        const FnSig* sig = callee.valid() ? ctx_.typed.sigs.fn(callee) : nullptr;
        if (sig != nullptr && sig->must_use) {
            warning(
                type_error::unused_value,
                span_of(expr->expr),
                std::format(
                    "unused result of `{}`; it is marked `@must_use`",
                    text(package_.defs[callee].name)
                )
            );
        }
    }
}

void BodyChecker::check_let(const front::LetStmt& let) {
    const TypeRef declared = let.type.valid() ? out_.ast_types[let.type.value] : TypeRef{};

    TypeRef actual;
    if (let.init.valid()) {
        actual = check_expr(let.init);
    }

    if (declared.valid() && actual.valid()) {
        static_cast<void>(coerce(actual, declared, span_of(let.init)));
    }

    TypeRef bound = declared;
    if (!bound.valid()) {
        const bool usable = actual.valid() && kind(actual) != TypeKind::Never;
        bound = usable ? actual : fresh();
    }

    check_pattern(let.pattern, bound);
}

std::optional<TypeRef> BodyChecker::const_param_ref(front::ExprId expr) {
    if (!expr.valid()) {
        return std::nullopt;
    }
    if (!std::holds_alternative<front::NameExpr>(ast().exprs[expr].data)) {
        return std::nullopt;
    }
    const Resolution& resolution = res_.of(expr);
    if (resolution.kind != ResKind::GenericParam) {
        return std::nullopt;
    }
    const auto& params = ast().generic_params;
    if (resolution.id >= params.size() || !params.storage()[resolution.id].is_const) {
        return std::nullopt;
    }
    return types_.const_param(unit_, resolution.id);
}

TypeRef BodyChecker::check_array(const front::ArrayExpr& expr) {
    if (expr.repeat) {
        const TypeRef element = check_expr(expr.value);
        static_cast<void>(check_expr(expr.count));
        const std::optional<std::uint64_t> count =
            ConstEval(ctx_.resolved, ctx_.interner).eval(unit_, expr.count);
        const std::optional<TypeRef> symbolic = const_param_ref(expr.count);
        if (!count && !symbolic) {
            error(
                type_error::array_length,
                span_of(expr.count),
                "array repeat count must be a constant integer"
            );
            return types_.array(element, 0);
        }
        repeats_.push_back(ArrayRepeatCheck{.type = element, .span = span_of(expr.value)});
        if (symbolic) {
            return types_.array_with_length(element, *symbolic);
        }
        return types_.array(element, *count);
    }

    const auto elements = ast().expr_lists[expr.elements];
    if (elements.empty()) {
        return types_.array(fresh(), 0);
    }

    const TypeRef element = check_expr(elements[0]);
    for (std::size_t i = 1; i < elements.size(); ++i) {
        const TypeRef next = check_expr(elements[i]);
        static_cast<void>(coerce(next, element, span_of(elements[i])));
    }

    return types_.array(element, elements.size());
}

}
