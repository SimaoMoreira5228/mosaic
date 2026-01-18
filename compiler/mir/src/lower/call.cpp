#include <variant>
#include <vector>

#include "def/builtin.hpp"
#include "lower/lowerer.hpp"
#include "types/subst.hpp"

namespace mosaic::mir {

bool FunctionLowerer::needs_slice_view(front::ExprId receiver, const sema::FnSig& sig) const {
    if (!sig.self_type.valid() || body_.types.kind(sig.self_type) != sema::TypeKind::Slice) {
        return false;
    }

    sema::TypeRef type = type_of(receiver);
    while (sema::is_reference(body_.types.kind(type))) {
        type = body_.types.inner(type);
    }

    const sema::TypeKind actual = body_.types.kind(type);
    return actual == sema::TypeKind::Array || actual == sema::TypeKind::SliceMut;
}

Operand FunctionLowerer::slice_view_receiver(front::ExprId receiver, front::Receiver mode) {
    const sema::TypeRef usize = primitive(sema::TypeKind::Usize);
    const base::Span span = span_of(receiver);

    sema::TypeRef type = type_of(receiver);
    const Place base =
        is_place_expr(receiver) ? lower_place(receiver) : builder_.place(materialize(receiver));
    const Place target = peeled(base, type);

    const sema::TypeRef element{body_.types.node(type).a};
    const sema::TypeRef slice_type = body_.types.slice(element, false);

    const LocalId length = new_temp(usize);
    builder_.emit(span, Assign{.dest = builder_.place(length), .value = Len{.place = target}});

    const LocalId view = new_temp(slice_type);
    builder_.emit(
        span,
        Assign{
            .dest = builder_.place(view),
            .value = Subslice{
                .place = target,
                .lower = int_operand(0, usize),
                .upper = operand_of(builder_.place(length), usize),
                .is_mut = false,
            },
        }
    );

    if (mode == front::Receiver::Value) {
        return operand_of(builder_.place(view), slice_type);
    }

    const sema::TypeRef ref_type = body_.types.ref(slice_type, false);
    const LocalId temp = new_temp(ref_type);
    builder_.emit(
        span,
        Assign{
            .dest = builder_.place(temp),
            .value = Borrow{.kind = BorrowKind::Shared, .place = builder_.place(view)},
        }
    );
    return operand_of(builder_.place(temp), ref_type);
}

Operand FunctionLowerer::receiver_operand(front::ExprId receiver, const sema::FnSig& sig) {
    const front::Receiver mode = sig.receiver;
    if (needs_slice_view(receiver, sig)) {
        return slice_view_receiver(receiver, mode);
    }

    sema::TypeRef type = type_of(receiver);

    if (mode == front::Receiver::Value) {
        if (!sema::is_reference(kind(type))) {
            return lower_operand(receiver);
        }

        const Place base =
            is_place_expr(receiver) ? lower_place(receiver) : builder_.place(materialize(receiver));
        const Place target = peeled(base, type);
        return operand_of(target, type);
    }

    const Place base =
        is_place_expr(receiver) ? lower_place(receiver) : builder_.place(materialize(receiver));
    const Place target = peeled(base, type);

    const bool is_mut = mode == front::Receiver::RefMut;
    const sema::TypeRef ref_type = body_.types.ref(type, is_mut);
    const LocalId temp = new_temp(ref_type);
    builder_.emit(
        span_of(receiver),
        Assign{
            .dest = builder_.place(temp),
            .value = Borrow{.kind = is_mut ? BorrowKind::Mut : BorrowKind::Shared, .place = target},
        }
    );
    return operand_of(builder_.place(temp), ref_type);
}

List<TypeArg>
FunctionLowerer::explicit_type_args(const sema::FnSig& sig, front::List<front::TypeId> generics) {
    if (generics.empty() || sig.generics.empty()) {
        return {};
    }

    const auto ids = ast_.type_lists[generics];
    if (ids.size() != sig.generics.count) {
        return {};
    }

    std::vector<TypeArg> args;
    args.reserve(ids.size());

    for (std::size_t i = 0; i < ids.size(); ++i) {
        args.push_back(
            TypeArg{
                .param =
                    body_.types.param(sig.unit, sig.generics.start + static_cast<std::uint32_t>(i)),
                .type = facts_.ast_types[ids[i].value],
            }
        );
    }

    return body_.type_args.add(args);
}

bool FunctionLowerer::build_direct_call(
    front::ExprId id,
    sema::DefId def,
    const sema::FnSig& sig,
    sema::TypeRef callee_type,
    std::optional<front::ExprId> receiver,
    std::span<const front::ExprId> args,
    front::ExprId block,
    front::List<front::TypeId> generics,
    PreparedCall& out
) {
    const base::Span span = span_of(id);
    const std::size_t mark = operands_.size();
    std::vector<sema::TypeRef> actual;
    actual.reserve(args.size() + 1);

    sema::TypeRef receiver_type;
    if (receiver) {
        receiver_type = type_of(*receiver);
        const Operand operand = receiver_operand(*receiver, sig);
        actual.push_back(operand_type(operand));
        operands_.push_back(operand);
    }

    const std::size_t first = actual.size();
    for (const front::ExprId arg : args) {
        actual.push_back(type_of(arg));
        const Operand operand = lower_operand(arg);
        operands_.push_back(operand);
    }

    if (block.valid()) {
        actual.push_back(type_of(block));
        operands_.push_back(lower_block_operand(block));
    }

    const std::span<const sema::TypeRef> given =
        std::span<const sema::TypeRef>(actual).subspan(first);

    std::vector<sema::TypeRef> params;
    List<TypeArg> type_args = explicit_type_args(sig, generics);
    const bool explicit_args = !type_args.empty();

    if (!explicit_args && callee_type.valid() && kind(callee_type) == sema::TypeKind::Fn) {
        const auto declared = body_.types.args(callee_type);
        params.assign(declared.begin(), declared.end());
        type_args = infer_type_args(sig, params, body_.types.ret(callee_type), callee_type, {});
    } else {
        if (!explicit_args) {
            type_args = infer_type_args(sig, given, type_of(id), callee_type, receiver_type);
        }

        const auto declared = typed_.types.args(sig.type);
        sema::Substitution subst(body_.types);
        for (const TypeArg& arg : body_.type_args[type_args]) {
            const sema::TypeNode node = body_.types.node(arg.param);
            subst.add(node.b, node.a, std::span<const sema::TypeRef>(&arg.type, 1));
        }
        for (const sema::TypeRef param : declared) {
            params.push_back(subst.apply(param));
        }
    }

    for (std::size_t i = 0; i < args.size() && i < params.size(); ++i) {
        Operand& operand = operands_[mark + first + i];
        operand = coerce_operand(operand, given[i], params[i], span);
    }

    out.callee = Callee{.kind = CalleeKind::Direct, .def = def, .type_args = type_args};
    out.args = builder_.add_operands(
        std::span<const Operand>(operands_).subspan(mark, operands_.size() - mark)
    );
    out.ret = type_of(id);
    operands_.resize(mark);
    return true;
}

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

void FunctionLowerer::emit_early_check(bool early_scope, base::Span span) {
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
        if (!early_scope) {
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
        emit_cleanups(0, ExitKind::Normal);
        suppress_early_checks_ = saved;
        builder_.terminate(span, Return{});
    }

    static_cast<void>(builder_.enter(normal));
}

void FunctionLowerer::emit_call(
    const PreparedCall& call,
    const Place& dest,
    sema::TypeRef dest_type,
    base::Span span,
    bool early_scope
) {
    const bool diverges = kind(call.ret) == sema::TypeKind::Never;
    const BlockId next = diverges ? BlockId{} : builder_.new_block();
    const bool coerce = !diverges && needs_coercion(call.ret, dest_type);
    const LocalId temp = coerce ? new_temp(call.ret) : LocalId{};

    const bool builtin = call.callee.kind == CalleeKind::Direct &&
        package_.defs[call.callee.def].kind == sema::DefKind::Builtin;
    const bool guarded =
        !diverges && !suppress_early_checks_ && (early_scope || (ctx_.early_returns && !builtin));

    if (guarded && early_scope) {
        const sema::TypeRef boolean = primitive(sema::TypeKind::Bool);
        const sema::TypeRef raw_u8 = body_.types.raw(primitive(sema::TypeKind::U8));
        const sema::TypeRef raw_return = body_.types.raw(ret_type_);

        assign(
            builder_.place(Body::return_local),
            ret_type_,
            Zero{.type = ret_type_},
            ret_type_,
            span
        );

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
                .value =
                    Borrow{.kind = BorrowKind::Raw, .place = builder_.place(Body::return_local)},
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

        builder_.terminate(
            span,
            Call{
                .callee = call.callee,
                .args = call.args,
                .dest = coerce ? builder_.place(temp) : dest,
                .target = next,
            }
        );

        if (builder_.enter(next)) {
            const LocalId leave = new_temp(primitive(sema::TypeKind::Void));
            const BlockId early = builder_.new_block();
            const BlockId normal = builder_.new_block();

            const LocalId pending = new_temp(boolean);
            builder_.emit(span, Assign{.dest = builder_.place(pending), .value = EarlyPending{}});
            builder_.terminate(
                span,
                Branch{
                    .condition = operand_of(builder_.place(pending), boolean),
                    .then_block = early,
                    .else_block = normal,
                }
            );

            if (builder_.enter(early)) {
                builder_.emit(
                    span,
                    Assign{
                        .dest = builder_.place(leave),
                        .value = EarlyLeave{
                            .previous_flag = builder_.place(previous_flag),
                            .previous_slot = builder_.place(previous_slot),
                        },
                    }
                );

                const bool saved = suppress_early_checks_;
                suppress_early_checks_ = true;
                emit_cleanups(0, ExitKind::Normal);
                suppress_early_checks_ = saved;
                builder_.terminate(span, Return{});
            }

            if (builder_.enter(normal)) {
                builder_.emit(
                    span,
                    Assign{
                        .dest = builder_.place(leave),
                        .value = EarlyLeave{
                            .previous_flag = builder_.place(previous_flag),
                            .previous_slot = builder_.place(previous_slot),
                        },
                    }
                );
            }
        }

        if (coerce) {
            assign(dest, dest_type, Use{.operand = move_of(builder_.place(temp))}, call.ret, span);
        }
        return;
    }

    builder_.terminate(
        span,
        Call{
            .callee = call.callee,
            .args = call.args,
            .dest = coerce ? builder_.place(temp) : dest,
            .target = next,
        }
    );

    if (diverges) {
        return;
    }

    static_cast<void>(builder_.enter(next));
    if (guarded) {
        emit_early_check(false, span);
    }
    if (coerce) {
        assign(dest, dest_type, Use{.operand = move_of(builder_.place(temp))}, call.ret, span);
    }
}

void FunctionLowerer::lower_direct_call(
    const Place& dest,
    sema::TypeRef dest_type,
    front::ExprId id,
    sema::DefId def,
    const sema::FnSig& sig,
    sema::TypeRef callee_type,
    std::optional<front::ExprId> receiver,
    std::span<const front::ExprId> args,
    front::ExprId block,
    front::List<front::TypeId> generics
) {
    PreparedCall call;
    if (!build_direct_call(id, def, sig, callee_type, receiver, args, block, generics, call)) {
        assign_unsupported(dest, dest_type, id, "this call");
        return;
    }
    emit_call(call, dest, dest_type, span_of(id), block_early_returns(block));
}

void FunctionLowerer::lower_call_into(
    const Place& dest,
    sema::TypeRef dest_type,
    front::ExprId id,
    const front::CallExpr& expr
) {
    if (expr.block.valid() && !block_lowerable(expr.block)) {
        assign_unsupported(dest, dest_type, expr.block, "a block argument");
        return;
    }

    const auto args = ast_.expr_lists[expr.args];
    const sema::Resolution& callee = res_.of(expr.callee);
    const bool is_def = callee.kind == sema::ResKind::Item || callee.kind == sema::ResKind::Builtin;

    front::List<front::TypeId> generics;
    if (const auto* name = std::get_if<front::NameExpr>(&ast_.exprs[expr.callee].data)) {
        generics = name->generics;
    }

    if (is_def) {
        const sema::DefId def{callee.id};
        const bool intrinsic = callee.kind == sema::ResKind::Builtin &&
            sema::builtin_kind(package_.defs[def]) == sema::BuiltinKind::Function;
        if (intrinsic) {
            lower_intrinsic(dest, dest_type, id, def, args, generics);
            return;
        }

        lower_path_call(dest, dest_type, id, callee, args, expr.block, generics);
        return;
    }

    const sema::TypeRef callee_type = type_of(expr.callee);
    if (kind(callee_type) != sema::TypeKind::Fn || expr.block.valid()) {
        assign_unsupported(dest, dest_type, id, "calling this value");
        return;
    }

    PreparedCall call;
    const std::size_t mark = operands_.size();
    operands_.push_back(Operand{});
    const Operand target = lower_operand(expr.callee);

    const auto params = body_.types.args(callee_type);
    const std::vector<sema::TypeRef> declared(params.begin(), params.end());
    for (std::size_t i = 0; i < args.size(); ++i) {
        const Operand operand =
            i < declared.size() ? lower_operand_as(args[i], declared[i]) : lower_operand(args[i]);
        operands_.push_back(operand);
    }

    call.callee = Callee{.kind = CalleeKind::Indirect, .value = target};
    call.args = builder_.add_operands(
        std::span<const Operand>(operands_).subspan(mark + 1, operands_.size() - mark - 1)
    );
    call.ret = body_.types.ret(callee_type);
    operands_.resize(mark);
    emit_call(call, dest, dest_type, span_of(id));
}

void FunctionLowerer::lower_path_call(
    const Place& dest,
    sema::TypeRef dest_type,
    front::ExprId id,
    const sema::Resolution& resolution,
    std::span<const front::ExprId> args,
    front::ExprId block,
    front::List<front::TypeId> generics
) {
    const CtorTarget ctor = ctor_of(resolution);
    if (ctor.is_ctor) {
        lower_variant_into(dest, dest_type, id, ctor.variant, args);
        return;
    }

    const bool is_def =
        resolution.kind == sema::ResKind::Item || resolution.kind == sema::ResKind::Builtin;
    const sema::DefId def{resolution.id};
    const sema::FnSig* sig = is_def ? typed_.sigs.fn(def) : nullptr;
    if (sig == nullptr) {
        assign_unsupported(dest, dest_type, id, "this call");
        return;
    }

    sema::TypeRef callee_type;
    if (const auto* call = std::get_if<front::CallExpr>(&ast_.exprs[id].data)) {
        callee_type = type_of(call->callee);
    }
    lower_direct_call(
        dest,
        dest_type,
        id,
        def,
        *sig,
        callee_type,
        std::nullopt,
        args,
        block,
        generics
    );
}

void FunctionLowerer::lower_method_call_into(
    const Place& dest,
    sema::TypeRef dest_type,
    front::ExprId id,
    const front::MethodCallExpr& expr
) {
    if (expr.block.valid() && !block_lowerable(expr.block)) {
        assign_unsupported(dest, dest_type, expr.block, "a block argument");
        return;
    }

    if (res_.of(id).resolved()) {
        lower_path_call(
            dest,
            dest_type,
            id,
            res_.of(id),
            ast_.expr_lists[expr.args],
            expr.block,
            expr.generics
        );
        return;
    }
    lower_instance_call(dest, dest_type, id, expr);
}

void FunctionLowerer::lower_instance_call(
    const Place& dest,
    sema::TypeRef dest_type,
    front::ExprId id,
    const front::MethodCallExpr& expr
) {
    const sema::DefId def = facts_.methods[id.value];
    const sema::FnSig* sig = def.valid() ? typed_.sigs.fn(def) : nullptr;

    if (sig != nullptr) {
        lower_direct_call(
            dest,
            dest_type,
            id,
            def,
            *sig,
            sema::TypeRef{},
            expr.receiver,
            ast_.expr_lists[expr.args],
            expr.block,
            expr.generics
        );
        return;
    }

    if (text(expr.name) == "len" && expr.args.empty()) {
        sema::TypeRef type = type_of(expr.receiver);
        const Place base = is_place_expr(expr.receiver)
            ? lower_place(expr.receiver)
            : builder_.place(materialize(expr.receiver));
        const Place target = peeled(base, type);
        assign(dest, dest_type, Len{.place = target}, type_of(id), span_of(id));
        return;
    }

    assign_unsupported(dest, dest_type, id, "this method call");
}

bool FunctionLowerer::prepare_call(front::ExprId id, PreparedCall& out) {
    const front::ExprData& data = ast_.exprs[id].data;
    bool built = false;

    if (const auto* call = std::get_if<front::CallExpr>(&data)) {
        const sema::Resolution& callee = res_.of(call->callee);
        const bool is_def =
            callee.kind == sema::ResKind::Item || callee.kind == sema::ResKind::Builtin;
        const sema::FnSig* sig = is_def ? typed_.sigs.fn(sema::DefId{callee.id}) : nullptr;

        front::List<front::TypeId> generics;
        if (const auto* name = std::get_if<front::NameExpr>(&ast_.exprs[call->callee].data)) {
            generics = name->generics;
        }

        if (sig != nullptr && !ctor_of(callee).is_ctor && !call->block.valid()) {
            built = build_direct_call(
                id,
                sema::DefId{callee.id},
                *sig,
                type_of(call->callee),
                std::nullopt,
                ast_.expr_lists[call->args],
                front::ExprId{},
                generics,
                out
            );
        }
    } else if (const auto* method = std::get_if<front::MethodCallExpr>(&data)) {
        const sema::Resolution& resolution = res_.of(id);
        const bool resolved = resolution.resolved();
        const sema::DefId def = resolved ? sema::DefId{resolution.id} : facts_.methods[id.value];
        const sema::FnSig* sig = def.valid() ? typed_.sigs.fn(def) : nullptr;

        if (sig != nullptr && !method->block.valid() && !ctor_of(resolution).is_ctor) {
            built = build_direct_call(
                id,
                def,
                *sig,
                sema::TypeRef{},
                resolved ? std::nullopt : std::optional(method->receiver),
                ast_.expr_lists[method->args],
                front::ExprId{},
                method->generics,
                out
            );
        }
    }

    if (!built) {
        return false;
    }

    std::vector<Operand> captured;
    for (const Operand& operand : body_.operands_of(out.args)) {
        const sema::TypeRef type = operand_type(operand);
        const LocalId temp = new_temp(type);
        builder_.emit(
            span_of(id),
            Assign{.dest = builder_.place(temp), .value = Use{.operand = operand}}
        );
        captured.push_back(operand_of(builder_.place(temp), type));
    }

    out.args = builder_.add_operands(captured);
    return true;
}

void FunctionLowerer::lower_intrinsic(
    const Place& dest,
    sema::TypeRef dest_type,
    front::ExprId id,
    sema::DefId def,
    std::span<const front::ExprId> args,
    front::List<front::TypeId> generics
) {
    const std::string_view name = text(package_.defs[def].name);
    const base::Span span = span_of(id);

    if (name == "size_of" || name == "align_of") {
        const auto types = ast_.type_lists[generics];
        if (types.size() != 1) {
            assign_unsupported(dest, dest_type, id, "this intrinsic");
            return;
        }

        const sema::TypeRef type = facts_.ast_types[types[0].value];
        Rvalue value = SizeOf{.type = type};
        if (name == "align_of") {
            value = AlignOf{.type = type};
        }
        assign(dest, dest_type, value, type_of(id), span);
        return;
    }

    if (name == "sqrt_f64" && args.size() == 1) {
        const Operand operand = lower_operand_as(args[0], primitive(sema::TypeKind::F64));
        assign(dest, dest_type, Unary{.op = UnaryOp::Sqrt, .operand = operand}, type_of(id), span);
        return;
    }

    if (name == "move" && args.size() == 1) {
        if (!is_place_expr(args[0])) {
            lower_into(dest, dest_type, args[0]);
            return;
        }

        const Place place = lower_place(args[0]);
        assign(dest, dest_type, Use{.operand = move_of(place)}, type_of(args[0]), span);
        return;
    }

    if (name == "assert" && !args.empty()) {
        const BlockId next = builder_.new_block();
        lower_branch(args[0], next, builder_.trap_block(TrapKind::AssertFailed));
        static_cast<void>(builder_.enter(next));
        assign_unit(dest, dest_type, span);
        return;
    }

    if (name == "unreachable") {
        builder_.terminate(span, Trap{.kind = TrapKind::Unreachable});
        return;
    }

    if (name.starts_with("wrapping_") && args.size() == 2) {
        const sema::TypeRef operand_type = type_of(args[0]);
        const Operand lhs = lower_operand_as(args[0], operand_type);
        const Operand rhs = lower_operand_as(args[1], operand_type);

        BinaryOp op = BinaryOp::Add;
        if (name == "wrapping_sub") {
            op = BinaryOp::Sub;
        } else if (name == "wrapping_mul") {
            op = BinaryOp::Mul;
        }
        assign(dest, dest_type, Binary{.op = op, .lhs = lhs, .rhs = rhs}, type_of(id), span);
        return;
    }

    if (name == "print") {
        const std::size_t mark = operands_.size();
        for (const front::ExprId arg : args) {
            operands_.push_back(lower_operand(arg));
        }

        const PreparedCall call{
            .callee = Callee{.kind = CalleeKind::Direct, .def = def},
            .args = builder_.add_operands(
                std::span<const Operand>(operands_).subspan(mark, operands_.size() - mark)
            ),
            .ret = primitive(sema::TypeKind::Void),
        };
        operands_.resize(mark);
        emit_call(call, dest, dest_type, span);
        return;
    }

    const base::SourceFile& file = ctx_.sources.file(package_.units[unit_].file);
    Constant constant{.kind = ConstKind::Str, .type = type_of(id)};

    if (name == "src_file") {
        constant.text = builder_.add_text(file.path());
    } else if (name == "src_func") {
        constant.text = builder_.add_text(text(body_.name));
    } else if (name == "src_line") {
        constant.kind = ConstKind::Int;
        constant.bits = file.line_column(span.start).line;
    } else {
        assign_unsupported(dest, dest_type, id, "this intrinsic");
        return;
    }

    assign(dest, dest_type, Use{.operand = builder_.constant_operand(constant)}, type_of(id), span);
}

}
