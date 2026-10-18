#include <array>

#include "lower/expr/adt.hpp"
#include "lower/lowerer.hpp"
#include "types/lower/subst.hpp"

namespace mosaic::mir {

void FunctionLowerer::lower_viewed_for(
    front::ExprId id,
    const front::ForExpr& expr,
    base::Span span
) {
    const sema::DefId view_method = facts_.methods[id.value];
    const sema::FnSig* sig = typed_.sigs.fn(view_method);
    const sema::TypeRef collection_reference = type_of(expr.iterable);
    const bool is_mut = kind(collection_reference) == sema::TypeKind::RefMut;
    if (sig == nullptr || !live()) {
        report_unsupported(span, "iterating over this type");
        return;
    }

    const List<TypeArg> type_args =
        infer_type_args(*sig, std::array{collection_reference}, {}, {}, collection_reference);

    sema::Substitution subst(body_.types);
    for (const TypeArg& arg : body_.type_args[type_args]) {
        const sema::TypeNode node = body_.types.node(arg.param);
        subst.add(node.b, node.a, std::span<const sema::TypeRef>(&arg.type, 1));
    }
    const sema::TypeRef view_type = subst.apply(typed_.types.ret(sig->type));
    const sema::TypeRef element = body_.types.element(view_type);

    const std::array<Operand, 1> arguments{lower_operand(expr.iterable)};
    const LocalId view = new_temp(view_type);
    emit_call(
        PreparedCall{
            .callee =
                Callee{.kind = CalleeKind::Direct, .def = view_method, .type_args = type_args},
            .args = builder_.add_operands(arguments),
            .ret = view_type,
        },
        builder_.place(view),
        view_type,
        span
    );

    lower_indexed_loop(
        expr,
        builder_.place(view),
        element,
        is_mut ? ItemMode::Mut : ItemMode::Shared,
        span
    );
}

void FunctionLowerer::lower_protocol_for(
    front::ExprId id,
    const front::ForExpr& expr,
    base::Span span
) {
    const sema::DefId next = facts_.methods[id.value];
    const sema::FnSig* sig = typed_.sigs.fn(next);
    if (sig == nullptr || !live()) {
        report_unsupported(span, "iterating over this type");
        return;
    }

    const sema::TypeRef iterator_type = type_of(expr.iterable);
    const sema::TypeRef element = facts_.patterns[expr.pattern.value];
    const sema::TypeRef option_type = body_.types.adt(typed_.prelude.option, std::array{element});
    const sema::TypeRef iterator_reference = body_.types.ref(iterator_type, true);

    const LocalId iterator = builder_.new_temp(iterator_type);
    register_local(iterator, span, true);
    lower_into(builder_.place(iterator), iterator_type, expr.iterable);

    const BlockId head = builder_.new_block();
    const BlockId body = builder_.new_block();
    const BlockId exit = builder_.new_block();
    const BlockId miss = ctx_.has_release_types ? builder_.new_block() : exit;
    const std::size_t mark = cleanup_.size();

    builder_.terminate(span, Goto{.target = head});
    static_cast<void>(builder_.enter(head));

    const LocalId handle = new_temp(iterator_reference);
    builder_.emit(
        span,
        Assign{
            .dest = builder_.place(handle),
            .value = Borrow{.kind = BorrowKind::Mut, .place = builder_.place(iterator)},
        }
    );

    const std::array<Operand, 1> arguments{move_of(builder_.place(handle))};
    const LocalId option = new_temp(option_type);
    emit_call(
        PreparedCall{
            .callee =
                Callee{
                    .kind = CalleeKind::Direct,
                    .def = next,
                    .type_args = infer_type_args(
                        *sig,
                        std::array{iterator_reference},
                        option_type,
                        {},
                        iterator_type
                    ),
                },
            .args = builder_.add_operands(arguments),
            .ret = option_type,
        },
        builder_.place(option),
        option_type,
        span
    );

    const sema::TypeRef discriminant_type = primitive(sema::TypeKind::Isize);
    const LocalId discriminant = new_temp(discriminant_type);
    builder_.emit(
        span,
        Assign{
            .dest = builder_.place(discriminant),
            .value = Discriminant{.place = builder_.place(option)},
        }
    );

    const std::uint32_t none_variant =
        find_variant(typed_, typed_.prelude.option, ctx_.interner, "None").value_or(0);
    const std::uint32_t some_variant =
        find_variant(typed_, typed_.prelude.option, ctx_.interner, "Some").value_or(0);
    const std::array<SwitchCase, 1> exhausted{
        SwitchCase{.value = none_variant, .target = miss},
    };
    builder_.terminate(
        span,
        Switch{
            .discriminant = operand_of(builder_.place(discriminant), discriminant_type),
            .cases = body_.cases.add(exhausted),
            .otherwise = body,
        }
    );

    static_cast<void>(builder_.enter(body));
    sema::TypeRef payload_type;
    const Place payload = variant_field(
        builder_.place(option),
        option_type,
        sema::VariantRef{.adt = typed_.prelude.option, .index = some_variant},
        0,
        payload_type
    );
    bind_pattern(expr.pattern, payload, payload_type);
    finish_pattern(expr.pattern, payload, payload_type);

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

    const std::vector<CleanupEntry> held = held_since(mark);
    pop_scope(mark);
    builder_.terminate(span, Goto{.target = head});

    if (miss != exit && builder_.enter(miss)) {
        run_held(held);
        builder_.terminate(span, Goto{.target = exit});
    }
    static_cast<void>(builder_.enter(exit));
}

}
