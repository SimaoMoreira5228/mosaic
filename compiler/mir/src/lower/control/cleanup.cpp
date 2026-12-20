#include <array>
#include <variant>

#include "lower/expr/adt.hpp"
#include "lower/lowerer.hpp"
#include "types/adt/variant.hpp"

namespace mosaic::mir {

void FunctionLowerer::push_entry(CleanupEntry entry) {
    entry.id = builder_.add_obligation(
        Obligation{
            .kind = entry.kind,
            .local = entry.local,
            .body = entry.body,
            .has_call = entry.has_call,
            .callee = entry.call.callee,
            .args = entry.call.args,
            .span = entry.span,
        }
    );
    builder_.emit(
        entry.span,
        ObligationEvent{.action = ObligationAction::Register, .id = entry.id, .point = {}}
    );
    cleanup_.push_back(entry);
}

void FunctionLowerer::register_drop(LocalId local, base::Span span) {
    CleanupEntry entry;
    entry.kind = ObligationKind::Drop;
    entry.local = local;
    entry.span = span;
    push_entry(entry);
}

void FunctionLowerer::register_local(LocalId local, base::Span span, bool owns_value) {
    if (!live()) {
        return;
    }

    CleanupEntry storage;
    storage.local = local;
    storage.span = span;
    storage.storage_only = true;
    cleanup_.push_back(storage);

    if (owns_value && copy_.needs_release(body_.locals[local.value].type)) {
        register_drop(local, span);
    }
}

void FunctionLowerer::register_defer(const front::DeferStmt& defer, base::Span span) {
    if (!defer.body.valid()) {
        return;
    }

    CleanupEntry entry;
    entry.kind = defer.on_error ? ObligationKind::ErrDefer : ObligationKind::Defer;
    entry.body = defer.body;
    entry.span = span;

    PreparedCall call;
    if (prepare_call(defer.body, call)) {
        entry.has_call = true;
        entry.call = call;
    }

    if (live()) {
        push_entry(entry);
    }
}

void FunctionLowerer::emit_deferred(const CleanupEntry& entry) {
    const std::size_t saved_floor = defer_loop_floor_;
    defer_loop_floor_ = loops_.size();
    ++in_defer_;

    if (entry.has_call) {
        const sema::TypeRef ret = entry.call.ret;
        emit_call(entry.call, builder_.place(new_temp(ret)), ret, entry.span);
    } else {
        lower_discard(entry.body);
    }

    --in_defer_;
    defer_loop_floor_ = saved_floor;
}

void FunctionLowerer::emit_release(
    const Place& place,
    sema::TypeRef type,
    base::Span span,
    base::Span exit
) {
    if (copy_.is_linear(type)) {
        builder_.emit(span, RequireConsumed{.place = place, .exit = exit});
        return;
    }
    builder_.emit(span, DropIfAvailable{.place = place, .point = exit});
}

void FunctionLowerer::emit_forget(const Place& place, sema::TypeRef type, base::Span span) {
    if (copy_.is_linear(type)) {
        builder_.emit(span, MarkConsumed{.place = place});
        return;
    }
    builder_.emit(span, DropIfAvailable{.place = place, .run_glue = false, .point = {}});
}

void FunctionLowerer::emit_overwrite_release(
    const Place& place,
    sema::TypeRef type,
    base::Span span
) {
    if (copy_.is_linear(type)) {
        builder_.emit(span, RequireConsumed{.place = place, .exit = span, .overwrite = true});
        return;
    }
    builder_.emit(span, DropIfAvailable{.place = place, .point = {}});
}

void FunctionLowerer::emit_cleanups(
    std::size_t down_to,
    ExitKind kind,
    base::Span exit,
    Leaves leaves
) {
    for (std::size_t i = cleanup_.size(); i > down_to; --i) {
        if (!live()) {
            return;
        }

        const CleanupEntry entry = cleanup_[i - 1];
        if (entry.storage_only) {
            if (leaves == Leaves::Scope) {
                builder_.emit(entry.span, StorageDead{.place = builder_.place(entry.local)});
            }
            continue;
        }

        const bool skipped = entry.kind == ObligationKind::ErrDefer && kind == ExitKind::Normal;

        builder_.emit(
            entry.span,
            ObligationEvent{
                .action = skipped ? ObligationAction::Discharge : ObligationAction::Run,
                .id = entry.id,
                .point = exit,
            }
        );
        if (skipped) {
            continue;
        }

        if (entry.kind == ObligationKind::Drop) {
            emit_release(
                builder_.place(entry.local),
                body_.locals[entry.local.value].type,
                entry.span,
                exit
            );
        } else {
            emit_deferred(entry);
        }
    }
}

std::vector<CleanupEntry> FunctionLowerer::held_since(std::size_t mark) const {
    if (!ctx_.has_release_types) {
        return {};
    }
    return std::vector<CleanupEntry>(
        cleanup_.begin() + static_cast<std::ptrdiff_t>(mark),
        cleanup_.end()
    );
}

void FunctionLowerer::run_held(const std::vector<CleanupEntry>& held) {
    if (held.empty()) {
        return;
    }

    const std::size_t base = cleanup_.size();
    cleanup_.insert(cleanup_.end(), held.begin(), held.end());
    emit_cleanups(base, ExitKind::Normal);
    cleanup_.resize(base);
}

void FunctionLowerer::pop_scope(std::size_t mark, base::Span exit) {
    emit_cleanups(mark, ExitKind::Normal, exit);
    cleanup_.resize(mark);
}

bool FunctionLowerer::has_pending_errdefer() const {
    for (const CleanupEntry& entry : cleanup_) {
        if (entry.kind == ObligationKind::ErrDefer) {
            return true;
        }
    }
    return false;
}

bool FunctionLowerer::is_fallible_return() const {
    if (kind(ret_type_) != sema::TypeKind::Adt) {
        return false;
    }

    const sema::DefId def = body_.types.adt_def(ret_type_);
    return def == typed_.prelude.result || def == typed_.prelude.option;
}

std::uint32_t FunctionLowerer::error_variant(sema::TypeRef type) const {
    const sema::DefId def = body_.types.adt_def(type);
    const bool is_result = def == typed_.prelude.result;
    return find_variant(typed_, def, ctx_.interner, is_result ? "Err" : "None").value_or(0);
}

std::optional<sema::VariantRef> FunctionLowerer::ctor_of_call(front::ExprId id) const {
    const front::ExprData& data = ast_.exprs[id].data;

    if (const auto* call = std::get_if<front::CallExpr>(&data)) {
        const CtorTarget target = ctor_of(res_.of(call->callee));
        return target.is_ctor ? std::optional(target.variant) : std::nullopt;
    }

    if (std::holds_alternative<front::MethodCallExpr>(data)) {
        const CtorTarget target = ctor_of(res_.of(id));
        return target.is_ctor ? std::optional(target.variant) : std::nullopt;
    }

    if (std::holds_alternative<front::NameExpr>(data)) {
        const CtorTarget target = ctor_of(res_.of(id));
        return target.is_ctor ? std::optional(target.variant) : std::nullopt;
    }
    return std::nullopt;
}

ReturnClass FunctionLowerer::classify_return(front::ExprId value) const {
    if (!is_fallible_return()) {
        return ReturnClass::Normal;
    }

    const std::optional<sema::VariantRef> ctor = ctor_of_call(value);
    if (ctor && ctor->adt == body_.types.adt_def(ret_type_)) {
        return ctor->index == error_variant(ret_type_) ? ReturnClass::Error : ReturnClass::Normal;
    }
    return ReturnClass::Dynamic;
}

void FunctionLowerer::emit_return_edge(ExitKind kind, base::Span span) {
    emit_cleanups(0, kind, span.empty() ? implicit_exit_ : span, Leaves::Function);
    builder_.terminate(span, Return{});
}

void FunctionLowerer::emit_return(ReturnClass cls, base::Span span) {
    if (!live()) {
        return;
    }

    if (cls == ReturnClass::Dynamic && !has_pending_errdefer()) {
        cls = ReturnClass::Normal;
    }

    if (cls != ReturnClass::Dynamic) {
        emit_return_edge(cls == ReturnClass::Error ? ExitKind::Error : ExitKind::Normal, span);
        return;
    }

    const sema::TypeRef discriminant_type = primitive(sema::TypeKind::Isize);
    const LocalId discriminant = new_temp(discriminant_type);
    builder_.emit(
        span,
        Assign{
            .dest = builder_.place(discriminant),
            .value = Discriminant{.place = builder_.place(Body::return_local)},
        }
    );

    const BlockId failure = builder_.new_block();
    const BlockId success = builder_.new_block();
    const std::array<SwitchCase, 1> arms{
        SwitchCase{.value = error_variant(ret_type_), .target = failure},
    };
    builder_.terminate(
        span,
        Switch{
            .discriminant = operand_of(builder_.place(discriminant), discriminant_type),
            .cases = body_.cases.add(arms),
            .otherwise = success,
        }
    );

    if (builder_.enter(failure)) {
        emit_return_edge(ExitKind::Error, span);
    }
    if (builder_.enter(success)) {
        emit_return_edge(ExitKind::Normal, span);
    }
}

}
