#include <variant>

#include "lower/lowerer.hpp"

namespace mosaic::mir {

void FunctionLowerer::enter_loop(const LoopFrame& frame) {
    loops_.push_back(frame);
}

void FunctionLowerer::leave_loop() {
    loops_.pop_back();
}

LoopFrame* FunctionLowerer::find_frame(std::optional<base::Symbol> label) {
    for (std::size_t i = loops_.size(); i > 0; --i) {
        LoopFrame& frame = loops_[i - 1];
        if (!label || frame.label == label) {
            return &frame;
        }
    }
    return nullptr;
}

bool FunctionLowerer::jump_allowed(const LoopFrame* frame, base::Span span, std::string_view what) {
    if (frame == nullptr) {
        report_unsupported(span, what);
        return false;
    }

    const std::size_t index = static_cast<std::size_t>(frame - loops_.data());
    if (in_defer_ > 0 && index < defer_loop_floor_) {
        report(
            lower_error::defer_control,
            span,
            "`break` and `continue` cannot leave a `defer` block"
        );
        return false;
    }
    return true;
}

void FunctionLowerer::lower_if_into(
    const Place& dest,
    sema::TypeRef dest_type,
    front::ExprId id,
    const front::IfExpr& expr
) {
    const base::Span span = span_of(id);
    const BlockId else_block = builder_.new_block();
    const BlockId join = builder_.new_block();
    const bool has_else = expr.else_branch.valid();
    const std::size_t mark = cleanup_.size();
    const bool has_pattern = expr.pattern.valid();
    Place pattern_place;
    sema::TypeRef pattern_type;
    std::vector<CleanupEntry> held;

    if (has_pattern) {
        pattern_place = lower_scrutinee(expr.condition, pattern_type);
        held = held_since(mark);
        test_pattern(expr.pattern, pattern_place, pattern_type, else_block);
        bind_pattern(expr.pattern, pattern_place, pattern_type);
        finish_pattern(expr.pattern, pattern_place, pattern_type);
    } else {
        const BlockId then_block = builder_.new_block();
        lower_branch(expr.condition, then_block, else_block);
        held = held_since(mark);
        static_cast<void>(builder_.enter(then_block));
    }

    if (has_else) {
        lower_into(dest, dest_type, expr.then_branch);
    } else {
        lower_discard(expr.then_branch);
    }
    pop_scope(mark);
    builder_.terminate(span, Goto{.target = join});

    if (builder_.enter(else_block)) {
        if (has_pattern) {
            release_failed_linear_pattern(expr.pattern, pattern_place, pattern_type, span);
        }
        run_held(held);
        if (has_else) {
            lower_into(dest, dest_type, expr.else_branch);
        }
        builder_.terminate(span, Goto{.target = join});
    }

    static_cast<void>(builder_.enter(join));
}

void FunctionLowerer::lower_while(const front::WhileExpr& expr, base::Span span) {
    const BlockId head = builder_.new_block();
    const BlockId exit = builder_.new_block();
    const BlockId miss = ctx_.has_release_types ? builder_.new_block() : exit;
    const std::size_t mark = cleanup_.size();

    builder_.terminate(span, Goto{.target = head});
    static_cast<void>(builder_.enter(head));

    const bool has_pattern = expr.pattern.valid();
    Place pattern_place;
    sema::TypeRef pattern_type;
    std::vector<CleanupEntry> held;
    if (has_pattern) {
        pattern_place = lower_scrutinee(expr.condition, pattern_type);
        held = held_since(mark);
        test_pattern(expr.pattern, pattern_place, pattern_type, miss);
        bind_pattern(expr.pattern, pattern_place, pattern_type);
        finish_pattern(expr.pattern, pattern_place, pattern_type);
    } else {
        const BlockId body = builder_.new_block();
        lower_branch(expr.condition, body, miss);
        held = held_since(mark);
        static_cast<void>(builder_.enter(body));
    }

    enter_loop(
        LoopFrame{
            .label = expr.label,
            .break_block = exit,
            .continue_block = head,
            .cleanup_mark = mark,
        }
    );
    lower_discard(expr.body);
    leave_loop();

    pop_scope(mark);
    builder_.terminate(span, Goto{.target = head});

    if (miss != exit && builder_.enter(miss)) {
        if (has_pattern) {
            release_failed_linear_pattern(expr.pattern, pattern_place, pattern_type, span);
        }
        run_held(held);
        builder_.terminate(span, Goto{.target = exit});
    }
    static_cast<void>(builder_.enter(exit));
}

void FunctionLowerer::lower_loop_into(
    const Place& dest,
    sema::TypeRef dest_type,
    const front::LoopExpr& expr,
    base::Span span
) {
    const BlockId head = builder_.new_block();
    const BlockId exit = builder_.new_block();

    builder_.terminate(span, Goto{.target = head});
    static_cast<void>(builder_.enter(head));

    enter_loop(
        LoopFrame{
            .label = expr.label,
            .break_block = exit,
            .continue_block = head,
            .cleanup_mark = cleanup_.size(),
            .has_dest = true,
            .dest = dest,
            .dest_type = dest_type,
        }
    );
    lower_discard(expr.body);
    leave_loop();

    builder_.terminate(span, Goto{.target = head});
    static_cast<void>(builder_.enter(exit));
}

void FunctionLowerer::lower_break(const front::BreakExpr& expr, base::Span span) {
    LoopFrame* frame = find_frame(expr.label);
    if (!jump_allowed(frame, span, "this `break`")) {
        return;
    }

    const LoopFrame target = *frame;
    if (expr.value.valid() && target.has_dest) {
        lower_into(target.dest, target.dest_type, expr.value);
    } else if (target.has_dest) {
        assign_unit(target.dest, target.dest_type, span);
    } else {
        lower_discard(expr.value);
    }

    emit_cleanups(target.cleanup_mark, ExitKind::Normal, span);
    builder_.terminate(span, Goto{.target = target.break_block});
}

void FunctionLowerer::lower_continue(const front::ContinueExpr& expr, base::Span span) {
    LoopFrame* frame = find_frame(expr.label);
    if (!jump_allowed(frame, span, "this `continue`")) {
        return;
    }

    const LoopFrame target = *frame;
    emit_cleanups(target.cleanup_mark, ExitKind::Normal, span);
    builder_.terminate(span, Goto{.target = target.continue_block});
}

void FunctionLowerer::emit_closure_early_return(base::Span span) {
    const LocalId signal = new_temp(primitive(sema::TypeKind::Void));
    builder_.emit(span, Assign{.dest = builder_.place(signal), .value = EarlySet{}});

    assign(builder_.place(Body::return_local), ret_type_, Zero{.type = ret_type_}, ret_type_, span);

    const bool saved = suppress_early_checks_;
    suppress_early_checks_ = true;
    emit_cleanups(0, ExitKind::Normal, span, Leaves::Function);
    suppress_early_checks_ = saved;
    builder_.terminate(span, Return{});
}

void FunctionLowerer::lower_return(front::ExprId value, base::Span span) {
    if (in_defer_ > 0) {
        report(lower_error::defer_control, span, "`return` is not allowed inside a `defer` block");
        return;
    }

    if (closure_ != nullptr) {
        const sema::TypeRef target = outer_return_type_;
        if (value.valid() && kind(target) != sema::TypeKind::Void) {
            const Place slot = early_return_slot(target, span);
            lower_into(slot, target, value);
        } else if (value.valid()) {
            lower_discard(value);
        }

        emit_closure_early_return(span);
        return;
    }

    ReturnClass cls = ReturnClass::Normal;
    if (value.valid()) {
        cls = classify_return(value);
        lower_into(builder_.place(Body::return_local), ret_type_, value);
    }
    emit_return(cls, span);
}

}
