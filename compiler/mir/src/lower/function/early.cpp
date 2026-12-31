#include "lower/lowerer.hpp"

namespace mosaic::mir {

bool FunctionLowerer::block_early_returns(front::ExprId block) const {
    if (!block.valid()) {
        return false;
    }

    const sema::TypeRef type = type_of(block);
    if (kind(type) != sema::TypeKind::Closure) {
        return false;
    }

    return typed_.closures.info(body_.types.node(type).a).early_return;
}

Place FunctionLowerer::early_return_slot(sema::TypeRef type, base::Span span) {
    const sema::TypeRef raw_u8 = body_.types.raw(primitive(sema::TypeKind::U8));
    const LocalId slot = new_temp(raw_u8);
    builder_.emit(span, Assign{.dest = builder_.place(slot), .value = EarlySlot{}});

    const sema::TypeRef raw_target = body_.types.raw(type);
    const LocalId typed = new_temp(raw_target);
    builder_.emit(
        span,
        Assign{
            .dest = builder_.place(typed),
            .value = Cast{
                .kind = CastKind::PtrToPtr,
                .operand = operand_of(builder_.place(slot), raw_u8),
                .target = raw_target,
            },
        }
    );

    return builder_.project(
        builder_.place(typed),
        Projection{.kind = ProjectionKind::Deref, .type = type}
    );
}

FunctionLowerer::EarlyScope FunctionLowerer::enter_early_scope(base::Span span) {
    const sema::TypeRef boolean = primitive(sema::TypeKind::Bool);
    const sema::TypeRef raw_u8 = body_.types.raw(primitive(sema::TypeKind::U8));
    const sema::TypeRef raw_return = body_.types.raw(ret_type_);

    assign(builder_.place(Body::return_local), ret_type_, Zero{.type = ret_type_}, ret_type_, span);

    const LocalId flag = new_temp(boolean);
    assign(builder_.place(flag), boolean, Zero{.type = boolean}, boolean, span);

    const sema::TypeRef flag_ref_type = body_.types.ref(boolean, true);
    const LocalId flag_ref = new_temp(flag_ref_type);
    builder_.emit(
        span,
        Assign{
            .dest = builder_.place(flag_ref),
            .value = Borrow{.kind = BorrowKind::Mut, .place = builder_.place(flag)},
        }
    );

    const LocalId slot_ref = new_temp(raw_return);
    builder_.emit(
        span,
        Assign{
            .dest = builder_.place(slot_ref),
            .value = Borrow{
                .kind = BorrowKind::Raw,
                .place = builder_.place(Body::return_local),
            },
        }
    );

    const LocalId previous_flag = new_temp(raw_u8);
    const LocalId previous_slot = new_temp(raw_u8);
    assign(builder_.place(previous_flag), raw_u8, Zero{.type = raw_u8}, raw_u8, span);
    assign(builder_.place(previous_slot), raw_u8, Zero{.type = raw_u8}, raw_u8, span);

    const LocalId enter = new_temp(primitive(sema::TypeKind::Void));
    builder_.emit(
        span,
        Assign{
            .dest = builder_.place(enter),
            .value = EarlyEnter{
                .flag = operand_of(builder_.place(flag_ref), flag_ref_type),
                .slot = operand_of(builder_.place(slot_ref), raw_return),
                .previous_flag = builder_.place(previous_flag),
                .previous_slot = builder_.place(previous_slot),
            },
        }
    );

    return EarlyScope{
        .leave = new_temp(primitive(sema::TypeKind::Void)),
        .previous_flag = builder_.place(previous_flag),
        .previous_slot = builder_.place(previous_slot),
        .active = true,
    };
}

void FunctionLowerer::emit_early_check(
    const EarlyScope& scope,
    const Place& result,
    base::Span span
) {
    const sema::TypeRef boolean = primitive(sema::TypeKind::Bool);
    const LocalId pending = new_temp(boolean);
    builder_.emit(span, Assign{.dest = builder_.place(pending), .value = EarlyPending{}});

    const BlockId early = builder_.new_block();
    const BlockId normal = builder_.new_block();
    builder_.terminate(
        span,
        Branch{
            .condition = operand_of(builder_.place(pending), boolean),
            .then_block = early,
            .else_block = normal,
        }
    );

    if (builder_.enter(early)) {
        builder_.emit(span, MarkConsumed{.place = result});
        if (scope.active) {
            builder_.emit(
                span,
                Assign{
                    .dest = builder_.place(scope.leave),
                    .value = EarlyLeave{
                        .previous_flag = scope.previous_flag,
                        .previous_slot = scope.previous_slot,
                    },
                }
            );
        } else {
            assign(
                builder_.place(Body::return_local),
                ret_type_,
                Zero{.type = ret_type_},
                ret_type_,
                span
            );
        }

        const bool saved = suppress_early_checks_;
        suppress_early_checks_ = true;
        emit_cleanups(0, ExitKind::Normal, span, Leaves::Function);
        suppress_early_checks_ = saved;
        builder_.terminate(span, Return{});
    }

    if (builder_.enter(normal) && scope.active) {
        builder_.emit(
            span,
            Assign{
                .dest = builder_.place(scope.leave),
                .value = EarlyLeave{
                    .previous_flag = scope.previous_flag,
                    .previous_slot = scope.previous_slot,
                },
            }
        );
    }
}

}
