#include <variant>
#include <vector>

#include "def/builtin.hpp"
#include "lower/lowerer.hpp"
#include "types/lower/subst.hpp"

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

Operand FunctionLowerer::lower_argument(front::ExprId arg) {
    const sema::TypeRef type = type_of(arg);
    const sema::TypeKind type_kind = kind(type);
    const bool reborrowable =
        type_kind == sema::TypeKind::RefMut || type_kind == sema::TypeKind::SliceMut;
    if (!live() || !reborrowable || !is_place_expr(arg)) {
        return lower_operand(arg);
    }

    const Place place = lower_place(arg);
    const base::Span span = span_of(arg);

    if (type_kind == sema::TypeKind::RefMut) {
        const sema::TypeRef inner = body_.types.inner(type);
        const Place target =
            builder_.project(place, Projection{.kind = ProjectionKind::Deref, .type = inner});
        const LocalId temp = new_temp(type);
        builder_.emit(
            span,
            Assign{
                .dest = builder_.place(temp),
                .value = Borrow{.kind = BorrowKind::Mut, .place = target},
            }
        );
        return operand_of(builder_.place(temp), type);
    }

    const sema::TypeRef usize = primitive(sema::TypeKind::Usize);
    const LocalId length = new_temp(usize);
    builder_.emit(span, Assign{.dest = builder_.place(length), .value = Len{.place = place}});

    const LocalId view = new_temp(type);
    builder_.emit(
        span,
        Assign{
            .dest = builder_.place(view),
            .value = Subslice{
                .place = place,
                .lower = int_operand(0, usize),
                .upper = operand_of(builder_.place(length), usize),
                .is_mut = true,
            },
        }
    );
    return operand_of(builder_.place(view), type);
}

Operand FunctionLowerer::lower_argument_as(front::ExprId arg, sema::TypeRef target) {
    const Operand operand = lower_argument(arg);
    return coerce_operand(operand, type_of(arg), target, span_of(arg));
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
FunctionLowerer::interface_generic_args(sema::TypeRef receiver, sema::DefId interface) {
    std::vector<TypeArg> args;
    if (!receiver.valid() || !interface.valid()) {
        return {};
    }

    const sema::TypeNode node = body_.types.node(receiver);
    if (node.kind != sema::TypeKind::Param || node.b == sema::builtin_unit) {
        return {};
    }

    const front::Ast& owner = package_.ast(node.b);
    const front::List<front::GenericParam> one{.start = node.a, .count = 1};
    const front::GenericParam& generic = owner.generic_params[one][0];

    const sema::Def& interface_def = package_.defs[interface];
    const front::Ast& interface_ast = package_.ast(interface_def.unit);
    const auto& decl = std::get<front::InterfaceItem>(interface_ast.items[interface_def.item].data);

    for (const front::TypeId bound : owner.type_lists[generic.bounds]) {
        const sema::Resolution& resolution = ctx_.resolved.units[node.b].of(bound);
        if (resolution.kind != sema::ResKind::Item && resolution.kind != sema::ResKind::Builtin) {
            continue;
        }
        const sema::DefId candidate{resolution.id};
        if (candidate != interface) {
            continue;
        }

        const auto* path = std::get_if<front::PathType>(&owner.types[bound].data);
        if (path == nullptr) {
            return {};
        }

        const auto bound_args = owner.type_lists[path->generics];
        const std::size_t count =
            bound_args.size() < decl.generics.count ? bound_args.size() : decl.generics.count;
        for (std::size_t i = 0; i < count; ++i) {
            const sema::TypeRef actual = ctx_.typed.units[node.b].ast_types[bound_args[i].value];
            const sema::TypeRef param = body_.types.param(
                interface_def.unit,
                decl.generics.start + static_cast<std::uint32_t>(i)
            );
            args.push_back(TypeArg{.param = param, .type = actual});
        }
        break;
    }
    return body_.type_args.add(args);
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
        const std::uint32_t index = sig.generics.start + static_cast<std::uint32_t>(i);
        const front::GenericParam& param =
            package_.ast(sig.unit).generic_params[front::List<front::GenericParam>{
                .start = index,
                .count = 1,
            }][0];
        const sema::TypeRef lowered = facts_.ast_types[ids[i].value];
        const sema::TypeRef param_type = param.is_const || kind(lowered) == sema::TypeKind::Const ||
                kind(lowered) == sema::TypeKind::ConstParam
            ? body_.types.const_param(sig.unit, index)
            : body_.types.param(sig.unit, index);
        args.push_back(TypeArg{.param = param_type, .type = lowered});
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
    PreparedCall& out,
    sema::TypeRef static_self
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
        const Operand operand = lower_argument(arg);
        operands_.push_back(operand);
    }

    if (block.valid()) {
        actual.push_back(type_of(block));
    }

    const std::span<const sema::TypeRef> given =
        std::span<const sema::TypeRef>(actual).subspan(first);

    std::vector<sema::TypeRef> params;
    List<TypeArg> type_args = explicit_type_args(sig, generics);
    const bool explicit_args = !type_args.empty();

    if (!explicit_args && callee_type.valid() && sema::is_fn_signature(kind(callee_type))) {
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

    for (std::size_t i = 0; i < args.size(); ++i) {
        Operand& operand = operands_[mark + first + i];
        if (i < params.size()) {
            operand = coerce_operand(operand, given[i], params[i], span);
            continue;
        }

        if (kind(given[i]) == sema::TypeKind::CStringView) {
            const sema::TypeRef pointer = body_.types.raw(primitive(sema::TypeKind::CChar));
            operand = coerce_operand(operand, given[i], pointer, span);
        }
    }

    const std::size_t explicit_params = block.valid() ? params.size() - 1 : params.size();
    for (std::size_t i = args.size(); i < explicit_params; ++i) {
        operands_.push_back(lower_default_argument(sig, i, params[i], span));
    }
    if (block.valid()) {
        operands_.push_back(lower_block_operand(block));
    }

    if (static_self.valid() && sig.owner.valid() &&
        package_.defs[sig.owner].kind == sema::DefKind::Interface) {
        const List<TypeArg> interface_args = interface_generic_args(static_self, sig.owner);
        if (!interface_args.empty()) {
            std::vector<TypeArg> merged(
                body_.type_args[type_args].begin(),
                body_.type_args[type_args].end()
            );
            for (const TypeArg& arg : body_.type_args[interface_args]) {
                merged.push_back(arg);
            }
            type_args = body_.type_args.add(merged);
        }
    }
    out.callee = Callee{
        .kind = CalleeKind::Direct,
        .def = def,
        .type_args = type_args,
        .self_type = static_self,
    };
    out.args = builder_.add_operands(
        std::span<const Operand>(operands_).subspan(mark, operands_.size() - mark)
    );
    out.ret = type_of(id);
    operands_.resize(mark);
    return true;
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
    const Place result = coerce ? builder_.place(temp) : dest;

    const bool builtin = call.callee.kind == CalleeKind::Direct &&
        package_.defs[call.callee.def].kind == sema::DefKind::Builtin;
    const bool guarded =
        !diverges && !suppress_early_checks_ && (early_scope || (ctx_.early_returns && !builtin));

    EarlyScope scope;
    if (guarded && early_scope) {
        scope = enter_early_scope(span);
    }

    builder_.terminate(
        span,
        Call{
            .callee = call.callee,
            .args = call.args,
            .dest = result,
            .target = next,
        }
    );

    if (diverges) {
        return;
    }

    static_cast<void>(builder_.enter(next));
    if (guarded) {
        emit_early_check(scope, result, span);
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
    front::List<front::TypeId> generics,
    sema::TypeRef static_self
) {
    PreparedCall call;
    if (!build_direct_call(
            id,
            def,
            sig,
            callee_type,
            receiver,
            args,
            block,
            generics,
            call,
            static_self
        )) {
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
    if (!sema::is_fn_signature(kind(callee_type)) || expr.block.valid()) {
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
            i < declared.size() ? lower_argument_as(args[i], declared[i]) : lower_argument(args[i]);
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
        const sema::Resolution& resolution = res_.of(id);
        const sema::DefId def{resolution.id};
        if (resolution.kind == sema::ResKind::Builtin &&
            sema::builtin_kind(package_.defs[def]) == sema::BuiltinKind::Function) {
            lower_intrinsic(dest, dest_type, id, def, ast_.expr_lists[expr.args], expr.generics);
            return;
        }
        lower_path_call(
            dest,
            dest_type,
            id,
            resolution,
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
        const bool interface_static = sig->is_static && sig->owner.valid() &&
            package_.defs[sig->owner].kind == sema::DefKind::Interface;
        lower_direct_call(
            dest,
            dest_type,
            id,
            def,
            *sig,
            sema::TypeRef{},
            interface_static ? std::nullopt : std::optional(expr.receiver),
            ast_.expr_lists[expr.args],
            expr.block,
            expr.generics,
            interface_static ? type_of(expr.receiver) : sema::TypeRef{}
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
            const bool interface_static = sig->is_static && sig->owner.valid() &&
                package_.defs[sig->owner].kind == sema::DefKind::Interface;
            built = build_direct_call(
                id,
                def,
                *sig,
                sema::TypeRef{},
                resolved || interface_static ? std::nullopt : std::optional(method->receiver),
                ast_.expr_lists[method->args],
                front::ExprId{},
                method->generics,
                out,
                interface_static ? type_of(method->receiver) : sema::TypeRef{}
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

    if (name == "format" || name == "write_fmt") {
        emit_format_intrinsic(dest, dest_type, id, args, name, span);
        return;
    }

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

    if (name == "ptr_read" && args.size() == 1) {
        const Operand pointer = lower_operand(args[0]);
        const sema::TypeRef element = body_.types.inner(type_of(args[0]));
        assign(
            dest,
            dest_type,
            RawMemory{
                .op = RawMemoryOp::Read,
                .pointer = pointer,
                .value = {},
                .count = {},
                .type = element,
            },
            type_of(id),
            span
        );
        return;
    }

    if (name == "ptr_write" && args.size() == 2) {
        const Operand pointer = lower_operand(args[0]);
        const sema::TypeRef element = body_.types.inner(type_of(args[0]));
        const LocalId slot = new_temp(element);
        assign(
            builder_.place(slot),
            element,
            Use{.operand = lower_operand_as(args[1], element)},
            element,
            span
        );
        assign(
            dest,
            dest_type,
            RawMemory{
                .op = RawMemoryOp::Write,
                .pointer = pointer,
                .value = move_of(builder_.place(slot)),
                .count = {},
                .type = element,
            },
            type_of(id),
            span
        );
        return;
    }

    if (name == "ptr_copy" && args.size() == 3) {
        const Operand target = lower_operand(args[0]);
        const Operand source = lower_operand(args[1]);
        const Operand count = lower_operand_as(args[2], primitive(sema::TypeKind::Usize));
        const sema::TypeRef element = body_.types.inner(type_of(args[0]));
        assign(
            dest,
            dest_type,
            RawMemory{
                .op = RawMemoryOp::Copy,
                .pointer = target,
                .value = source,
                .count = count,
                .type = element,
            },
            type_of(id),
            span
        );
        return;
    }

    if (name == "ptr_drop_in_place" && args.size() == 1) {
        const sema::TypeRef pointer_type = type_of(args[0]);
        const sema::TypeRef element = body_.types.inner(pointer_type);
        const LocalId pointer = materialize(args[0]);
        const Place target = builder_.project(
            builder_.place(pointer),
            Projection{.kind = ProjectionKind::Deref, .type = element}
        );
        if (copy_.needs_drop(element)) {
            builder_.emit(span, DropIfAvailable{.place = target, .point = {}});
        }
        assign_unit(dest, dest_type, span);
        return;
    }

    if (name == "sqrt_f64" && args.size() == 1) {
        const Operand operand = lower_operand_as(args[0], primitive(sema::TypeKind::F64));
        assign(dest, dest_type, Unary{.op = UnaryOp::Sqrt, .operand = operand}, type_of(id), span);
        return;
    }

    const bool slice_parts = name == "slice_from_parts" || name == "slice_mut_from_parts";
    if ((slice_parts || name == "string_view_from_parts" || name == "byte_view_from_parts") &&
        args.size() == 2) {
        const Operand pointer = lower_operand(args[0]);
        const Operand length = lower_operand_as(args[1], primitive(sema::TypeKind::Usize));
        assign(dest, dest_type, ViewParts{.pointer = pointer, .length = length}, type_of(id), span);
        return;
    }

    if ((name == "c_string_view_from_raw" || name == "c_string_view_as_raw") && args.size() == 1) {
        const Operand operand = lower_operand(args[0]);
        const CStringRawOp op =
            name == "c_string_view_from_raw" ? CStringRawOp::FromRaw : CStringRawOp::AsRaw;
        assign(dest, dest_type, CStringRaw{.op = op, .operand = operand}, type_of(id), span);
        return;
    }

    if (name == "abandon_unchecked" && args.size() == 1) {
        const sema::TypeRef type = type_of(args[0]);
        if (is_place_expr(args[0])) {
            emit_forget(lower_place(args[0]), type, span);
        } else {
            const LocalId temp = new_temp(type);
            lower_into(builder_.place(temp), type, args[0]);
            emit_forget(builder_.place(temp), type, span);
        }
        assign_unit(dest, dest_type, span);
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

    if (name.starts_with("atomic_") && !args.empty()) {
        const sema::TypeRef pointer_type = type_of(args[0]);
        const sema::TypeRef element = body_.types.inner(pointer_type);
        const Operand pointer = lower_operand_as(args[0], pointer_type);

        Atomic rvalue{
            .op = AtomicOp::Load,
            .pointer = pointer,
            .value = {},
            .expected = {},
            .type = element,
        };

        if (name == "atomic_load") {
            rvalue.op = AtomicOp::Load;
        } else if (name == "atomic_store") {
            rvalue.op = AtomicOp::Store;
            if (args.size() > 1) {
                rvalue.value = lower_operand_as(args[1], element);
            }
        } else if (name == "atomic_swap") {
            rvalue.op = AtomicOp::Swap;
            if (args.size() > 1) {
                rvalue.value = lower_operand_as(args[1], element);
            }
        } else if (name == "atomic_compare_exchange") {
            rvalue.op = AtomicOp::CompareExchange;
            if (args.size() > 1) {
                rvalue.expected = lower_operand_as(args[1], element);
            }
            if (args.size() > 2) {
                rvalue.value = lower_operand_as(args[2], element);
            }
        } else if (name == "atomic_fetch_add") {
            rvalue.op = AtomicOp::FetchAdd;
            if (args.size() > 1) {
                rvalue.value = lower_operand_as(args[1], element);
            }
        } else if (name == "atomic_fetch_sub") {
            rvalue.op = AtomicOp::FetchSub;
            if (args.size() > 1) {
                rvalue.value = lower_operand_as(args[1], element);
            }
        } else if (name == "atomic_fetch_and") {
            rvalue.op = AtomicOp::FetchAnd;
            if (args.size() > 1) {
                rvalue.value = lower_operand_as(args[1], element);
            }
        } else if (name == "atomic_fetch_or") {
            rvalue.op = AtomicOp::FetchOr;
            if (args.size() > 1) {
                rvalue.value = lower_operand_as(args[1], element);
            }
        } else if (name == "atomic_fetch_xor") {
            rvalue.op = AtomicOp::FetchXor;
            if (args.size() > 1) {
                rvalue.value = lower_operand_as(args[1], element);
            }
        } else {
            assign_unsupported(dest, dest_type, id, "this intrinsic");
            return;
        }

        assign(dest, dest_type, rvalue, type_of(id), span);
        return;
    }

    if (name.starts_with("thread_") || name.starts_with("channel_")) {
        const auto generic_list = ast_.type_lists[generics];
        const auto generic_at = [&](std::size_t index) -> sema::TypeRef {
            if (index >= generic_list.size()) {
                return {};
            }
            return facts_.ast_types[generic_list[index].value];
        };
        const sema::TypeRef usize = primitive(sema::TypeKind::Usize);

        if (name == "thread_spawn" && args.size() == 1) {
            const sema::TypeRef entry_type = generic_at(0);
            const sema::TypeRef result_type = generic_at(1);
            const Operand entry = lower_argument(args[0]);
            assign(
                dest,
                dest_type,
                Thread{
                    .op = ThreadOp::Spawn,
                    .handle = {},
                    .entry = entry,
                    .entry_type = entry_type,
                    .result_type = result_type,
                },
                type_of(id),
                span
            );
            return;
        }

        if (name == "thread_join" && args.size() == 1) {
            const sema::TypeRef result_type = generic_at(0);
            const Operand handle = lower_argument_as(args[0], usize);
            assign(
                dest,
                dest_type,
                Thread{
                    .op = ThreadOp::Join,
                    .handle = handle,
                    .entry = {},
                    .entry_type = {},
                    .result_type = result_type,
                },
                type_of(id),
                span
            );
            return;
        }

        if (name == "thread_detach" && args.size() == 1) {
            const Operand handle = lower_argument_as(args[0], usize);
            assign(
                dest,
                dest_type,
                Thread{
                    .op = ThreadOp::Detach,
                    .handle = handle,
                    .entry = {},
                    .entry_type = {},
                    .result_type = {},
                },
                type_of(id),
                span
            );
            return;
        }

        if (name == "channel_create" && args.size() == 4) {
            const sema::TypeRef element_type = generic_at(0);
            const sema::TypeRef allocator_type = generic_at(1);
            const sema::TypeRef buffer_type = body_.types.raw(primitive(sema::TypeKind::U8));
            const Operand buffer = lower_argument_as(args[0], buffer_type);
            const Operand capacity = lower_argument_as(args[1], usize);
            const Operand allocator = lower_argument(args[2]);
            const Operand release = lower_argument(args[3]);
            assign(
                dest,
                dest_type,
                Channel{
                    .op = ChannelOp::Create,
                    .handle = {},
                    .value = {},
                    .buffer = buffer,
                    .capacity = capacity,
                    .allocator = allocator,
                    .release = release,
                    .element_type = element_type,
                    .allocator_type = allocator_type,
                },
                type_of(id),
                span
            );
            return;
        }

        if (name == "channel_send" && args.size() == 2) {
            const sema::TypeRef element_type = generic_at(0);
            const Operand handle = lower_argument_as(args[0], usize);
            const Operand value = lower_argument_as(args[1], element_type);
            assign(
                dest,
                dest_type,
                Channel{
                    .op = ChannelOp::Send,
                    .handle = handle,
                    .value = value,
                    .buffer = {},
                    .capacity = {},
                    .allocator = {},
                    .release = {},
                    .element_type = element_type,
                    .allocator_type = {},
                },
                type_of(id),
                span
            );
            return;
        }

        if (name == "channel_recv" && args.size() == 1) {
            const sema::TypeRef element_type = generic_at(0);
            const Operand handle = lower_argument_as(args[0], usize);
            assign(
                dest,
                dest_type,
                Channel{
                    .op = ChannelOp::Recv,
                    .handle = handle,
                    .value = {},
                    .buffer = {},
                    .capacity = {},
                    .allocator = {},
                    .release = {},
                    .element_type = element_type,
                    .allocator_type = {},
                },
                type_of(id),
                span
            );
            return;
        }

        if (name == "channel_close_sender" || name == "channel_close_receiver" ||
            name == "channel_clone_sender") {
            if (args.size() != 1) {
                assign_unsupported(dest, dest_type, id, "this intrinsic");
                return;
            }
            ChannelOp op = ChannelOp::CloseSender;
            if (name == "channel_close_receiver") {
                op = ChannelOp::CloseReceiver;
            } else if (name == "channel_clone_sender") {
                op = ChannelOp::CloneSender;
            }
            const Operand handle = lower_argument_as(args[0], usize);
            assign(
                dest,
                dest_type,
                Channel{
                    .op = op,
                    .handle = handle,
                    .value = {},
                    .buffer = {},
                    .capacity = {},
                    .allocator = {},
                    .release = {},
                    .element_type = {},
                    .allocator_type = {},
                },
                type_of(id),
                span
            );
            return;
        }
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

    if (name == "trap_set_handler" && args.size() == 1) {
        const Operand handler = lower_operand(args[0]);
        assign(
            dest,
            dest_type,
            SetTrapHandler{.handler = handler},
            primitive(sema::TypeKind::Void),
            span
        );
        return;
    }

    const base::SourceFile& file = ctx_.sources.file(package_.units[unit_].file);
    Constant constant{.kind = ConstKind::Str, .type = type_of(id)};

    if (name == "target_os") {
        constant.text = builder_.add_text(ctx_.target.os_name());
    } else if (name == "target_arch") {
        constant.text = builder_.add_text(ctx_.target.arch_name());
    } else if (name == "target_libc") {
        constant.text = builder_.add_text(ctx_.target.libc_name());
    } else if (name == "target_triple") {
        const std::string triple = ctx_.target.clang_triple();
        constant.text = builder_.add_text(triple);
    } else if (name == "src_file") {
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
