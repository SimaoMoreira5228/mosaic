#include <array>

#include "lower/expr/adt.hpp"
#include "lower/lowerer.hpp"

namespace mosaic::mir {

void FunctionLowerer::lower_try_into(
    const Place& dest,
    sema::TypeRef dest_type,
    front::ExprId id,
    const front::TryExpr& expr
) {
    const base::Span span = span_of(id);
    if (in_defer_ > 0) {
        report(lower_error::defer_control, span, "`try` is not allowed inside a `defer` block");
        return;
    }

    const sema::TypeRef return_adt = closure_ != nullptr ? outer_return_type_ : ret_type_;
    const bool fallible = kind(return_adt) == sema::TypeKind::Adt &&
        (body_.types.adt_def(return_adt) == typed_.prelude.result ||
         body_.types.adt_def(return_adt) == typed_.prelude.option);

    sema::TypeRef type;
    const Place operand = lower_scrutinee(expr.operand, type);
    const sema::AdtInfo* info = adt_info_of(typed_, body_.types, type);
    if (info == nullptr || !fallible || !live()) {
        assign_unsupported(dest, dest_type, id, "this `try`");
        return;
    }

    const sema::DefId adt = body_.types.adt_def(type);
    const bool is_result = adt == typed_.prelude.result;
    const std::uint32_t failure = error_variant(type);
    const std::uint32_t success =
        find_variant(typed_, adt, ctx_.interner, is_result ? "Ok" : "Some").value_or(0);

    const sema::TypeRef discriminant_type = primitive(sema::TypeKind::Isize);
    const LocalId discriminant = new_temp(discriminant_type);
    builder_.emit(
        span,
        Assign{.dest = builder_.place(discriminant), .value = Discriminant{.place = operand}}
    );

    const BlockId failure_block = builder_.new_block();
    const BlockId success_block = builder_.new_block();
    const std::array<SwitchCase, 1> arms{SwitchCase{.value = failure, .target = failure_block}};
    builder_.terminate(
        span,
        Switch{
            .discriminant = operand_of(builder_.place(discriminant), discriminant_type),
            .cases = body_.cases.add(arms),
            .otherwise = success_block,
        }
    );

    if (builder_.enter(failure_block)) {
        const std::size_t mark = operands_.size();

        if (is_result) {
            sema::TypeRef payload_type;
            const Place payload = variant_field(
                operand,
                type,
                sema::VariantRef{.adt = adt, .index = failure},
                0,
                payload_type
            );
            Operand carried = operand_of(payload, payload_type);

            const sema::DefId conversion = facts_.methods[id.value];
            if (conversion.valid()) {
                const sema::TypeRef target = body_.types.args(return_adt)[1];
                carried = convert_error(conversion, carried, target, span);
            }
            operands_.push_back(carried);
        }

        const List<Operand> list = builder_.add_operands(
            std::span<const Operand>(operands_).subspan(mark, operands_.size() - mark)
        );
        operands_.resize(mark);

        const Aggregate error{
            .kind = AggregateKind::Variant,
            .type = return_adt,
            .variant = error_variant(return_adt),
            .operands = list,
        };

        if (closure_ != nullptr) {
            const Place slot = early_return_slot(return_adt, span);
            assign(slot, return_adt, error, return_adt, span);

            const LocalId signal = new_temp(primitive(sema::TypeKind::Void));
            builder_.emit(span, Assign{.dest = builder_.place(signal), .value = EarlySet{}});

            assign(
                builder_.place(Body::return_local),
                ret_type_,
                Zero{.type = ret_type_},
                ret_type_,
                span
            );
            forget_consumed(operand, type, span);
            builder_.terminate(span, Return{});
        } else {
            builder_.emit(span, Assign{.dest = builder_.place(Body::return_local), .value = error});
            forget_consumed(operand, type, span);
            emit_return_edge(ExitKind::Error, span);
        }
    }

    if (!builder_.enter(success_block)) {
        return;
    }

    sema::TypeRef value_type;
    const Place value =
        variant_field(operand, type, sema::VariantRef{.adt = adt, .index = success}, 0, value_type);
    if (kind(value_type) != sema::TypeKind::Void) {
        assign(dest, dest_type, Use{.operand = operand_of(value, value_type)}, value_type, span);
    }
    forget_consumed(operand, type, span);
}

Operand FunctionLowerer::convert_error(
    sema::DefId from,
    const Operand& payload,
    sema::TypeRef target,
    base::Span span
) {
    const std::array<Operand, 1> args{payload};
    const PreparedCall call{
        .callee = Callee{.kind = CalleeKind::Direct, .def = from},
        .args = builder_.add_operands(args),
        .ret = target,
    };

    const LocalId converted = new_temp(target);
    emit_call(call, builder_.place(converted), target, span);
    return operand_of(builder_.place(converted), target);
}

}
