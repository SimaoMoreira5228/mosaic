#include <algorithm>
#include <format>
#include <utility>
#include <variant>

#include "check/body/checker.hpp"
#include "types/core/errors.hpp"

namespace mosaic::sema {

void BodyChecker::check_block_unhinted(front::ExprId block) {
    if (!block.valid()) {
        return;
    }

    block_hint_ = TypeRef{};
    static_cast<void>(check_expr(block));
}

TypeRef BodyChecker::fn_bound_of_param(TypeRef param) const {
    const TypeNode node = types_.node(param);
    if (node.kind != TypeKind::Param || node.b == builtin_unit) {
        return TypeRef{};
    }

    const front::Ast& owner = package_.ast(node.b);
    const front::List<front::GenericParam> one{.start = node.a, .count = 1};
    const front::GenericParam& generic = owner.generic_params[one][0];

    TypeRef once;
    for (const front::TypeId bound : owner.type_lists[generic.bounds]) {
        const DefId interface = ctx_.lowerer.bound_def(node.b, bound);
        const TypeRef sig = ctx_.typed.units[node.b].ast_types[bound.value];
        if (!sig.valid()) {
            continue;
        }

        const TypeKind kind = ctx_.typed.types.kind(sig);
        if (interface == ctx_.typed.prelude.fn_interface && kind == TypeKind::Fn) {
            return sig;
        }
        if (interface == ctx_.typed.prelude.fn_once_interface && kind == TypeKind::FnOnce &&
            !once.valid()) {
            once = sig;
        }
    }

    return once;
}

TypeRef BodyChecker::fn_hint_of(TypeRef param) {
    const TypeRef resolved = infer_.resolve(param);
    const TypeKind resolved_kind = types_.kind(resolved);

    if (resolved_kind == TypeKind::Param) {
        return fn_bound_of_param(resolved);
    }
    if (resolved_kind != TypeKind::Infer) {
        return TypeRef{};
    }

    TypeRef once;
    for (const BoundCheck& bound : bounds_) {
        if (!bound.fn_sig.valid() || infer_.resolve(bound.type) != resolved) {
            continue;
        }

        if (bound.interface == ctx_.typed.prelude.fn_interface) {
            return bound.fn_sig;
        }
        if (bound.interface == ctx_.typed.prelude.fn_once_interface && !once.valid()) {
            once = bound.fn_sig;
        }
    }

    return once;
}

void BodyChecker::check_block_against(front::ExprId block, TypeRef param) {
    const TypeRef hint = fn_hint_of(param);

    if (!hint.valid()) {
        if (kind(param) != TypeKind::Error) {
            error(
                type_error::block_param,
                span_of(block),
                "a block argument needs a last parameter whose type has an `Fn` or `FnOnce` bound"
            );
        }

        check_block_unhinted(block);
        return;
    }

    block_hint_ = hint;
    const TypeRef actual = check_expr(block);
    static_cast<void>(coerce(actual, param, span_of(block)));
}

TypeRef BodyChecker::check_closure(front::ExprId id, const front::ClosureExpr& expr) {
    const TypeRef hint = std::exchange(block_hint_, TypeRef{});
    const ClosureScope* scope = res_.closure_scope(id);
    const std::size_t saved_floor = std::exchange(loop_floor_, loops_.size());

    if (!hint.valid() || scope == nullptr) {
        if (expr.body.valid()) {
            static_cast<void>(check_expr(expr.body));
        }

        loop_floor_ = saved_floor;
        return primitive(TypeKind::Error);
    }

    const TypeNode sig = types_.node(infer_.resolve(hint));
    const std::size_t mark = scratch_.size();
    for (const TypeRef param : types_.args_of(sig)) {
        scratch_.push_back(param);
    }

    const std::size_t count = scratch_.size() - mark;
    const TypeRef ret{sig.a};
    const auto names = ast().symbol_lists[expr.params];

    if (!names.empty() && names.size() != count) {
        error(
            type_error::arity,
            span_of(id),
            std::format(
                "this block declares {} parameter(s), but the callee passes {}",
                names.size(),
                count
            )
        );
    } else if (names.empty() && count > 1) {
        error(
            type_error::arity,
            span_of(id),
            std::format("the callee passes {} arguments; name them as `{{ a, b => ... }}`", count)
        );
    }

    const std::size_t declared = names.empty() ? std::min<std::size_t>(count, 1) : names.size();
    for (std::size_t i = 0; i < declared && i < count; ++i) {
        locals_[scope->first + i] = scratch_[mark + i];
    }
    scratch_.resize(mark);

    if (names.empty() && count == 0) {
        locals_[scope->first] = primitive(TypeKind::Void);
    }

    const std::uint32_t closure = ctx_.typed.closures.add(
        ClosureInfo{
            .unit = unit_,
            .expr = id,
            .sig = hint,
            .outer_return = ret_,
            .is_move = expr.is_move,
            .is_once = kind(hint) == TypeKind::FnOnce,
            .first_local = scope->first,
            .end_local = scope->end,
        }
    );

    closure_frames_.push_back(ClosureFrame{.id = closure, .first = scope->first});
    if (expr.body.valid()) {
        const TypeRef actual = check_expr(expr.body);
        static_cast<void>(coerce(actual, ret, span_of(expr.body)));
    }
    closure_frames_.pop_back();

    capture_scratch_.clear();
    std::size_t kept = 0;
    for (const PendingCapture& pending : pending_captures_) {
        if (pending.closure != closure) {
            pending_captures_[kept++] = pending;
            continue;
        }

        const TypeRef type = locals_[pending.local];
        capture_scratch_.push_back(
            Capture{
                .local = pending.local,
                .type = type.valid() ? type : primitive(TypeKind::Error),
                .mutated = pending.mutated,
                .name = res_.locals[range_.start + pending.local].name,
            }
        );
    }
    pending_captures_.resize(kept);

    std::ranges::sort(capture_scratch_, {}, &Capture::local);
    ctx_.typed.closures.set_captures(closure, capture_scratch_);

    loop_floor_ = saved_floor;
    return types_.closure(closure);
}

void BodyChecker::record_capture(std::uint32_t local, bool mutated) {
    for (std::size_t i = closure_frames_.size(); i > 0; --i) {
        const ClosureFrame& frame = closure_frames_[i - 1];
        if (local >= frame.first) {
            return;
        }

        bool found = false;
        for (PendingCapture& pending : pending_captures_) {
            if (pending.closure == frame.id && pending.local == local) {
                pending.mutated = pending.mutated || mutated;
                found = true;
                break;
            }
        }

        if (!found) {
            pending_captures_.push_back(
                PendingCapture{.closure = frame.id, .local = local, .mutated = mutated}
            );
        }
    }
}

void BodyChecker::note_early_return() {
    if (closure_frames_.empty()) {
        return;
    }

    ClosureInfo& info = ctx_.typed.closures.mutate(closure_frames_.front().id);
    info.early_return = true;
    info.outer_return = ret_;
}

void BodyChecker::note_mutation(front::ExprId place) {
    if (closure_frames_.empty()) {
        return;
    }

    front::ExprId current = place;
    while (current.valid()) {
        const front::ExprData& data = ast().exprs[current].data;

        if (std::holds_alternative<front::NameExpr>(data) ||
            std::holds_alternative<front::SelfExpr>(data)) {
            const Resolution& resolution = res_.of(current);
            if (resolution.kind == ResKind::Local) {
                note_capture(resolution.id, true);
            } else if (resolution.kind == ResKind::Field) {
                note_capture(0, true);
            }
            return;
        }

        if (const auto* field = std::get_if<front::FieldExpr>(&data)) {
            current = res_.of(current).resolved() ? front::ExprId{} : field->base;
        } else if (const auto* index = std::get_if<front::IndexExpr>(&data)) {
            current = index->base;
        } else if (const auto* unary = std::get_if<front::UnaryExpr>(&data)) {
            current = unary->op == front::UnaryOp::Deref ? unary->operand : front::ExprId{};
        } else {
            return;
        }
    }
}

void BodyChecker::finish_closures(Finalizer& finalizer) {
    for (std::size_t id = closure_base_; id < ctx_.typed.closures.size(); ++id) {
        ClosureInfo& info = ctx_.typed.closures.mutate(static_cast<std::uint32_t>(id));
        info.sig = finalizer.finalize(info.sig);

        for (Capture& capture : ctx_.typed.closures.mutate_captures(info)) {
            capture.type = finalizer.finalize(capture.type);
        }
    }
}

}
