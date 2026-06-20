#include <format>
#include <variant>

#include "check/body/checker.hpp"
#include "types/core/errors.hpp"

namespace mosaic::sema {

void BodyChecker::check_condition(front::ExprId condition) {
    if (!condition.valid()) {
        return;
    }

    const TypeRef type = check_expr(condition);
    static_cast<void>(coerce(type, primitive(TypeKind::Bool), span_of(condition)));
}

TypeRef BodyChecker::check_if(const front::IfExpr& expr) {
    if (expr.pattern.valid()) {
        const TypeRef scrutinee = check_expr(expr.condition);
        check_pattern(expr.pattern, scrutinee);
    } else {
        check_condition(expr.condition);
    }

    const TypeRef then_type =
        expr.then_branch.valid() ? check_expr(expr.then_branch) : primitive(TypeKind::Void);
    if (!expr.else_branch.valid()) {
        return primitive(TypeKind::Void);
    }

    const TypeRef else_type = check_expr(expr.else_branch);
    return join(then_type, else_type, span_of(expr.else_branch));
}

TypeRef BodyChecker::check_while(const front::WhileExpr& expr) {
    if (expr.pattern.valid()) {
        const TypeRef scrutinee = check_expr(expr.condition);
        check_pattern(expr.pattern, scrutinee);
    } else {
        check_condition(expr.condition);
    }

    loops_.push_back(
        LoopFrame{.label = expr.label, .is_loop = false, .has_break = false, .break_type = {}}
    );
    if (expr.body.valid()) {
        static_cast<void>(check_expr(expr.body));
    }
    loops_.pop_back();

    return primitive(TypeKind::Void);
}

TypeRef BodyChecker::check_for(const front::ForExpr& expr) {
    TypeRef element = primitive(TypeKind::Error);

    if (expr.iterable.valid()) {
        const TypeRef iterable = check_expr(expr.iterable);
        const auto* range = std::get_if<front::RangeExpr>(&ast().exprs[expr.iterable].data);

        if (range != nullptr) {
            const front::ExprId bound = range->lower.valid() ? range->lower : range->upper;
            element = bound.valid() ? out_.exprs[bound.value] : element;

            const TypeNode node = types_.node(infer_.resolve(element));
            const bool integral = is_integer(node.kind) || node.kind == TypeKind::Error ||
                (node.kind == TypeKind::Infer && infer_.kind_of(node.a) == VarKind::Int);
            if (!integral) {
                error(
                    type_error::mismatch,
                    span_of(expr.iterable),
                    std::format("range bounds must be integers, found `{}`", show(element))
                );
            }
        } else {
            const TypeRef peeled = peel_references(iterable);
            const TypeKind peeled_kind = types_.kind(peeled);
            if (peeled_kind == TypeKind::Array || is_slice(peeled_kind)) {
                element = types_.element(peeled);
            }
        }
    }

    check_pattern(expr.pattern, element);

    loops_.push_back(
        LoopFrame{.label = expr.label, .is_loop = false, .has_break = false, .break_type = {}}
    );
    if (expr.body.valid()) {
        static_cast<void>(check_expr(expr.body));
    }
    loops_.pop_back();

    return primitive(TypeKind::Void);
}

TypeRef BodyChecker::check_loop(const front::LoopExpr& expr) {
    loops_.push_back(
        LoopFrame{.label = expr.label, .is_loop = true, .has_break = false, .break_type = {}}
    );
    if (expr.body.valid()) {
        static_cast<void>(check_expr(expr.body));
    }

    const LoopFrame frame = loops_.back();
    loops_.pop_back();

    if (!frame.has_break) {
        return primitive(TypeKind::Never);
    }
    return frame.break_type.valid() ? frame.break_type : primitive(TypeKind::Void);
}

LoopFrame* BodyChecker::find_loop(std::optional<base::Symbol> label, base::Span span) {
    for (std::size_t i = loops_.size(); i > loop_floor_; --i) {
        LoopFrame& frame = loops_[i - 1];
        if (!label || frame.label == label) {
            return &frame;
        }
    }

    const std::string message = label
        ? std::format("no enclosing loop is labeled `{}`", text(*label))
        : std::string("`break` or `continue` outside of a loop");
    error(type_error::jump, span, message);
    return nullptr;
}

TypeRef BodyChecker::check_break(const front::BreakExpr& expr, base::Span span) {
    TypeRef value = primitive(TypeKind::Void);
    if (expr.value.valid()) {
        value = check_expr(expr.value);
    }

    LoopFrame* frame = find_loop(expr.label, span);
    if (frame == nullptr) {
        return primitive(TypeKind::Never);
    }

    frame->has_break = true;

    if (expr.value.valid() && !frame->is_loop) {
        error(type_error::jump, span, "`break` with a value is only allowed inside `loop`");
        return primitive(TypeKind::Never);
    }

    if (!frame->is_loop) {
        return primitive(TypeKind::Never);
    }

    if (!frame->break_type.valid()) {
        frame->break_type = value;
        return primitive(TypeKind::Never);
    }

    const TypeRef expected = frame->break_type;
    const base::Span where = expr.value.valid() ? span_of(expr.value) : span;
    static_cast<void>(coerce(value, expected, where));
    return primitive(TypeKind::Never);
}

TypeRef BodyChecker::check_continue(const front::ContinueExpr& expr, base::Span span) {
    static_cast<void>(find_loop(expr.label, span));
    return primitive(TypeKind::Never);
}

TypeRef BodyChecker::check_return(const front::ReturnExpr& expr, base::Span span) {
    note_early_return();

    if (expr.value.valid()) {
        const TypeRef value = check_expr(expr.value);
        if (ret_.valid()) {
            static_cast<void>(coerce(value, ret_, span_of(expr.value)));
        }
        return primitive(TypeKind::Never);
    }

    if (ret_.valid() && !infer_.unify(ret_, primitive(TypeKind::Void))) {
        error(
            type_error::mismatch,
            span,
            std::format("`return` without a value in a function returning `{}`", show(ret_))
        );
    }

    return primitive(TypeKind::Never);
}

TypeRef BodyChecker::check_try(front::ExprId id, const front::TryExpr& expr, base::Span span) {
    if (!expr.operand.valid()) {
        return primitive(TypeKind::Error);
    }

    const TypeRef operand = infer_.resolve(check_expr(expr.operand));
    const TypeNode node = types_.node(operand);
    const Prelude& prelude = ctx_.typed.prelude;

    const bool unknown = node.kind == TypeKind::Error || node.kind == TypeKind::Never ||
        (node.kind == TypeKind::Infer && infer_.kind_of(node.a) == VarKind::General);
    if (unknown) {
        return primitive(TypeKind::Error);
    }

    const bool is_result = node.kind == TypeKind::Adt && DefId{node.a} == prelude.result;
    const bool is_option = node.kind == TypeKind::Adt && DefId{node.a} == prelude.option;

    if (!is_result && !is_option) {
        error(
            type_error::try_error,
            span,
            std::format("`try` requires a `Result` or `Option`, found `{}`", show(operand))
        );
        return primitive(TypeKind::Error);
    }

    note_early_return();

    const TypeRef ret = ret_.valid() ? infer_.resolve(ret_) : primitive(TypeKind::Error);
    const TypeNode ret_node = types_.node(ret);
    const TypeRef success = types_.args(operand)[0];

    if (ret_node.kind == TypeKind::Error) {
        return success;
    }

    const DefId wanted = is_result ? prelude.result : prelude.option;
    if (ret_node.kind != TypeKind::Adt || DefId{ret_node.a} != wanted) {
        error(
            type_error::try_error,
            span,
            std::format(
                "`try` on `{}` requires the function to return `{}`, found `{}`",
                show(operand),
                is_result ? "Result" : "Option",
                show(ret)
            )
        );
        return success;
    }

    if (is_result) {
        const TypeRef error_type = types_.args(operand)[1];
        const TypeRef ret_error = types_.args(ret)[1];

        if (!infer_.unify(error_type, ret_error)) {
            const FromImpl* conversion = find_conversion(ret_error, error_type);
            if (conversion != nullptr && conversion->method.valid()) {
                out_.methods[id.value] = conversion->method;
            } else {
                error(
                    type_error::try_error,
                    span,
                    std::format(
                        "the error type `{}` does not match the function's error type `{}`; "
                        "declare `extend {} : From<{}>` to convert it",
                        show(error_type),
                        show(ret_error),
                        show(ret_error),
                        show(error_type)
                    )
                );
            }
        }
    }

    return success;
}

TypeRef BodyChecker::check_match(front::ExprId id, const front::MatchExpr& expr) {
    const TypeRef scrutinee = check_expr(expr.scrutinee);

    TypeRef result;
    for (const front::MatchArm& arm : ast().match_arms[expr.arms]) {
        check_pattern(arm.pattern, scrutinee);
        check_condition(arm.guard);

        if (!arm.body.valid()) {
            continue;
        }

        const TypeRef body = check_expr(arm.body);
        result = result.valid() ? join(result, body, span_of(arm.body)) : body;
    }

    check_coverage(expr, scrutinee, span_of(id));
    return result.valid() ? result : primitive(TypeKind::Never);
}

const FromImpl* BodyChecker::find_conversion(TypeRef target, TypeRef source) {
    const TypeRef resolved = infer_.resolve(target);
    if (types_.kind(resolved) != TypeKind::Adt) {
        return nullptr;
    }

    const DefId def = types_.adt_def(resolved);
    for (const FromImpl& impl : ctx_.typed.sigs.froms()) {
        if (impl.target == def && infer_.unify(impl.source, source)) {
            return &impl;
        }
    }

    return nullptr;
}

}
