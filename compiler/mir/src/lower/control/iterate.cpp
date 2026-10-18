#include <variant>

#include "lower/lowerer.hpp"

namespace mosaic::mir {

void FunctionLowerer::lower_for(front::ExprId id, const front::ForExpr& expr, base::Span span) {
    if (!expr.iterable.valid()) {
        return;
    }

    const auto* range = std::get_if<front::RangeExpr>(&ast_.exprs[expr.iterable].data);
    if (range == nullptr) {
        if (!facts_.methods[id.value].valid()) {
            lower_sequence_for(expr, span);
        } else if (sema::is_reference(kind(type_of(expr.iterable)))) {
            lower_viewed_for(id, expr, span);
        } else {
            lower_protocol_for(id, expr, span);
        }
        return;
    }

    if (!range->lower.valid() || !range->upper.valid()) {
        report_unsupported(span, "an open-ended range in a `for` loop");
        return;
    }
    lower_range_for(expr, *range, span);
}

void FunctionLowerer::lower_range_for(
    const front::ForExpr& expr,
    const front::RangeExpr& range,
    base::Span span
) {
    const sema::TypeRef element = type_of(range.lower);
    const sema::TypeRef boolean = primitive(sema::TypeKind::Bool);

    const LocalId index = builder_.new_local(LocalDecl{.type = element, .is_mut = true});
    lower_into(builder_.place(index), element, range.lower);
    const Operand end = lower_operand_as(range.upper, element);
    const LocalId limit = new_temp(element);
    builder_.emit(span, Assign{.dest = builder_.place(limit), .value = Use{.operand = end}});

    const BlockId head = builder_.new_block();
    const BlockId body = builder_.new_block();
    const BlockId step = builder_.new_block();
    const BlockId exit = builder_.new_block();
    const std::size_t mark = cleanup_.size();

    builder_.terminate(span, Goto{.target = head});
    static_cast<void>(builder_.enter(head));

    const LocalId inside = new_temp(boolean);
    builder_.emit(
        span,
        Assign{
            .dest = builder_.place(inside),
            .value = Binary{
                .op = BinaryOp::Lt,
                .lhs = operand_of(builder_.place(index), element),
                .rhs = operand_of(builder_.place(limit), element),
            },
        }
    );
    builder_.terminate(
        span,
        Branch{
            .condition = operand_of(builder_.place(inside), boolean),
            .then_block = body,
            .else_block = exit,
        }
    );

    static_cast<void>(builder_.enter(body));
    bind_pattern(expr.pattern, builder_.place(index), element);
    finish_pattern(expr.pattern, builder_.place(index), element);

    enter_loop(
        LoopFrame{
            .label = expr.label,
            .break_block = exit,
            .continue_block = step,
            .cleanup_mark = mark,
        }
    );
    lower_discard(expr.body);
    leave_loop();

    pop_scope(mark);
    builder_.terminate(span, Goto{.target = step});

    if (builder_.enter(step)) {
        builder_.emit(
            span,
            Assign{
                .dest = builder_.place(index),
                .value = Binary{
                    .op = BinaryOp::Add,
                    .lhs = operand_of(builder_.place(index), element),
                    .rhs = int_operand(1, element),
                },
            }
        );
        builder_.terminate(span, Goto{.target = head});
    }
    static_cast<void>(builder_.enter(exit));
}

void FunctionLowerer::lower_sequence_for(const front::ForExpr& expr, base::Span span) {
    sema::TypeRef container_type;
    const Place scrutinee = lower_scrutinee(expr.iterable, container_type);
    const Place container = peeled(scrutinee, container_type);

    const sema::TypeKind container_kind = kind(container_type);
    if (container_kind != sema::TypeKind::Array && !sema::is_slice(container_kind)) {
        report_unsupported(span, "iterating over this type");
        return;
    }
    const sema::TypeRef element = body_.types.element(container_type);
    lower_indexed_loop(expr, container, element, ItemMode::Value, span);
}

void FunctionLowerer::lower_indexed_loop(
    const front::ForExpr& expr,
    const Place& container,
    sema::TypeRef element,
    ItemMode mode,
    base::Span span
) {
    const sema::TypeRef usize = primitive(sema::TypeKind::Usize);
    const sema::TypeRef boolean = primitive(sema::TypeKind::Bool);

    const LocalId length = new_temp(usize);
    builder_.emit(span, Assign{.dest = builder_.place(length), .value = Len{.place = container}});

    const LocalId index = builder_.new_local(LocalDecl{.type = usize, .is_mut = true});
    builder_.emit(
        span,
        Assign{.dest = builder_.place(index), .value = Use{.operand = int_operand(0, usize)}}
    );

    const BlockId head = builder_.new_block();
    const BlockId body = builder_.new_block();
    const BlockId step = builder_.new_block();
    const BlockId exit = builder_.new_block();
    const std::size_t mark = cleanup_.size();

    builder_.terminate(span, Goto{.target = head});
    static_cast<void>(builder_.enter(head));

    const LocalId inside = new_temp(boolean);
    builder_.emit(
        span,
        Assign{
            .dest = builder_.place(inside),
            .value = Binary{
                .op = BinaryOp::Lt,
                .lhs = operand_of(builder_.place(index), usize),
                .rhs = operand_of(builder_.place(length), usize),
            },
        }
    );
    builder_.terminate(
        span,
        Branch{
            .condition = operand_of(builder_.place(inside), boolean),
            .then_block = body,
            .else_block = exit,
        }
    );

    static_cast<void>(builder_.enter(body));
    const Place item = builder_.project(
        container,
        Projection{
            .kind = ProjectionKind::Index,
            .checked = false,
            .value = index.value,
            .type = element,
        }
    );
    if (mode == ItemMode::Value) {
        bind_pattern(expr.pattern, item, element);
        finish_pattern(expr.pattern, item, element);
    } else {
        const sema::TypeRef reference = body_.types.ref(element, mode == ItemMode::Mut);
        const LocalId handle = new_temp(reference);
        builder_.emit(
            span,
            Assign{
                .dest = builder_.place(handle),
                .value = Borrow{
                    .kind = mode == ItemMode::Mut ? BorrowKind::Mut : BorrowKind::Shared,
                    .place = item,
                },
            }
        );
        bind_pattern(expr.pattern, builder_.place(handle), reference);
        finish_pattern(expr.pattern, builder_.place(handle), reference);
    }

    enter_loop(
        LoopFrame{
            .label = expr.label,
            .break_block = exit,
            .continue_block = step,
            .cleanup_mark = mark,
        }
    );
    lower_discard(expr.body);
    leave_loop();

    pop_scope(mark);
    builder_.terminate(span, Goto{.target = step});

    if (builder_.enter(step)) {
        builder_.emit(
            span,
            Assign{
                .dest = builder_.place(index),
                .value = Binary{
                    .op = BinaryOp::Add,
                    .lhs = operand_of(builder_.place(index), usize),
                    .rhs = int_operand(1, usize),
                },
            }
        );
        builder_.terminate(span, Goto{.target = head});
    }
    static_cast<void>(builder_.enter(exit));
}

}
