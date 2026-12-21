#include <array>
#include <variant>

#include "lower/lowerer.hpp"

namespace mosaic::mir {

namespace {

std::optional<BinaryOp> plain_op(front::BinaryOp op) {
    using front::BinaryOp;

    switch (op) {
    case BinaryOp::Add:
    case BinaryOp::AddAssign:
        return mir::BinaryOp::Add;
    case BinaryOp::Sub:
    case BinaryOp::SubAssign:
        return mir::BinaryOp::Sub;
    case BinaryOp::Mul:
    case BinaryOp::MulAssign:
        return mir::BinaryOp::Mul;
    case BinaryOp::Div:
    case BinaryOp::DivAssign:
        return mir::BinaryOp::Div;
    case BinaryOp::Rem:
    case BinaryOp::RemAssign:
        return mir::BinaryOp::Rem;
    case BinaryOp::BitAnd:
    case BinaryOp::BitAndAssign:
        return mir::BinaryOp::BitAnd;
    case BinaryOp::BitOr:
    case BinaryOp::BitOrAssign:
        return mir::BinaryOp::BitOr;
    case BinaryOp::BitXor:
    case BinaryOp::BitXorAssign:
        return mir::BinaryOp::BitXor;
    case BinaryOp::Shl:
    case BinaryOp::ShlAssign:
        return mir::BinaryOp::Shl;
    case BinaryOp::Shr:
    case BinaryOp::ShrAssign:
        return mir::BinaryOp::Shr;
    case BinaryOp::Eq:
        return mir::BinaryOp::Eq;
    case BinaryOp::Ne:
        return mir::BinaryOp::Ne;
    case BinaryOp::Lt:
        return mir::BinaryOp::Lt;
    case BinaryOp::Le:
        return mir::BinaryOp::Le;
    case BinaryOp::Gt:
        return mir::BinaryOp::Gt;
    case BinaryOp::Ge:
        return mir::BinaryOp::Ge;
    default:
        return std::nullopt;
    }
}

std::optional<CastKind> cast_kind(sema::TypeKind from, sema::TypeKind to) {
    using sema::TypeKind;

    if (sema::is_integer(from) && sema::is_integer(to)) {
        return CastKind::IntToInt;
    }
    if (sema::is_integer(from) && sema::is_float(to)) {
        return CastKind::IntToFloat;
    }
    if (sema::is_float(from) && sema::is_integer(to)) {
        return CastKind::FloatToInt;
    }
    if (sema::is_float(from) && sema::is_float(to)) {
        return CastKind::FloatToFloat;
    }
    if (from == TypeKind::Bool && sema::is_integer(to)) {
        return CastKind::BoolToInt;
    }
    if (from == TypeKind::Char && sema::is_integer(to)) {
        return CastKind::CharToInt;
    }
    if (sema::is_integer(from) && to == TypeKind::Char) {
        return CastKind::IntToChar;
    }
    if (from == TypeKind::Adt && sema::is_integer(to)) {
        return CastKind::EnumToInt;
    }
    if (from == TypeKind::Raw && to == TypeKind::Raw) {
        return CastKind::PtrToPtr;
    }
    if (from == TypeKind::Raw && sema::is_integer(to)) {
        return CastKind::PtrToInt;
    }
    if (sema::is_integer(from) && to == TypeKind::Raw) {
        return CastKind::IntToPtr;
    }
    if (sema::is_reference(from) && to == TypeKind::Raw) {
        return CastKind::RefToPtr;
    }
    if ((from == TypeKind::StringView && to == TypeKind::ByteView) ||
        (from == TypeKind::ByteView && to == TypeKind::StringView)) {
        return CastKind::Coerce;
    }
    return std::nullopt;
}

bool narrows(sema::TypeKind from, sema::TypeKind to) {
    if (!sema::is_integer(from) || !sema::is_integer(to)) {
        return false;
    }

    const bool from_signed = sema::is_signed(from);
    const bool to_signed = sema::is_signed(to);
    if (from_signed == to_signed) {
        return sema::integer_bits(to) < sema::integer_bits(from);
    }
    if (from_signed) {
        return true;
    }
    return sema::integer_bits(to) <= sema::integer_bits(from);
}

bool constant_fits(std::uint64_t bits, sema::TypeKind from, sema::TypeKind to) {
    const unsigned from_bits = sema::integer_bits(from);
    const unsigned to_bits = sema::integer_bits(to);

    bool negative = false;
    std::uint64_t magnitude = bits;
    if (from_bits < 64) {
        magnitude &= (std::uint64_t{1} << from_bits) - 1;
    }

    if (sema::is_signed(from)) {
        const std::uint64_t sign = std::uint64_t{1} << (from_bits - 1);
        negative = (magnitude & sign) != 0;
        if (negative) {
            const std::uint64_t mask =
                from_bits < 64 ? (std::uint64_t{1} << from_bits) - 1 : ~std::uint64_t{0};
            magnitude = ((~magnitude) + 1) & mask;
        }
    }

    if (sema::is_signed(to)) {
        const std::uint64_t limit = std::uint64_t{1} << (to_bits - 1);
        return negative ? magnitude <= limit : magnitude < limit;
    }
    if (negative) {
        return magnitude == 0;
    }
    return to_bits == 64 || magnitude < (std::uint64_t{1} << to_bits);
}

Operand inspected(Operand operand) {
    if (operand.kind == OperandKind::Move) {
        operand.kind = OperandKind::Copy;
    }
    return operand;
}

}

bool FunctionLowerer::is_checked_type(sema::TypeRef type) const {
    const sema::TypeKind type_kind = kind(body_.types.underlying(type));
    return sema::is_integer(type_kind) || type_kind == sema::TypeKind::Param;
}

bool FunctionLowerer::constant_shift_safe(
    BinaryOp op,
    const Operand& count,
    sema::TypeRef value_type
) const {
    if (op != BinaryOp::Shl && op != BinaryOp::Shr) {
        return false;
    }
    if (count.kind != OperandKind::Constant) {
        return false;
    }

    const Constant& constant = body_.constant(count.constant);
    if (constant.kind != ConstKind::Int) {
        return false;
    }

    const sema::TypeKind count_kind = kind(body_.types.underlying(constant.type));
    if (!sema::is_integer(count_kind)) {
        return false;
    }

    const std::uint32_t count_bits = sema::integer_bits(count_kind);
    const std::uint64_t raw =
        count_bits >= 64 ? constant.bits : constant.bits & ((std::uint64_t{1} << count_bits) - 1);
    if (sema::is_signed(count_kind)) {
        const std::uint64_t sign = std::uint64_t{1} << (count_bits - 1);
        if ((raw & sign) != 0) {
            return false;
        }
    }

    const sema::TypeKind value_kind = kind(body_.types.underlying(value_type));
    if (!sema::is_integer(value_kind)) {
        return false;
    }
    return raw < sema::integer_bits(value_kind);
}

void FunctionLowerer::emit_checked(
    BinaryOp op,
    const Operand& lhs,
    const Operand& rhs,
    const Place& dest,
    base::Span span
) {
    const BlockId next = builder_.new_block();
    builder_.terminate(
        span,
        Checked{
            .op = op,
            .lhs = lhs,
            .rhs = rhs,
            .dest = dest,
            .target = next,
            .trap = builder_.trap_block(TrapKind::Overflow),
        }
    );
    static_cast<void>(builder_.enter(next));
}

void FunctionLowerer::emit_arith(
    BinaryOp op,
    const Operand& lhs,
    const Operand& rhs,
    sema::TypeRef type,
    const Place& dest,
    base::Span span
) {
    if (is_checkable(op) && is_checked_type(type)) {
        if (constant_shift_safe(op, rhs, type)) {
            builder_.emit(
                span,
                Assign{.dest = dest, .value = Binary{.op = op, .lhs = lhs, .rhs = rhs}}
            );
            return;
        }
        emit_checked(op, lhs, rhs, dest, span);
        return;
    }
    builder_.emit(span, Assign{.dest = dest, .value = Binary{.op = op, .lhs = lhs, .rhs = rhs}});
}

void FunctionLowerer::lower_binary_into(
    const Place& dest,
    sema::TypeRef dest_type,
    front::ExprId id,
    const front::BinaryExpr& expr
) {
    const base::Span span = span_of(id);

    if (expr.op == front::BinaryOp::And || expr.op == front::BinaryOp::Or) {
        lower_logical_into(dest, dest_type, id);
        return;
    }

    const std::optional<BinaryOp> op = plain_op(expr.op);
    const bool assignment = expr.op >= front::BinaryOp::Assign;
    if (assignment || !op) {
        lower_assign(id, expr, span);
        assign_unit(dest, dest_type, span);
        return;
    }

    if (const sema::DefId method = facts_.methods[id.value]; method.valid()) {
        lower_operator_into(dest, dest_type, id, expr, method);
        return;
    }

    Operand lhs = lower_operand(expr.lhs);
    Operand rhs = lower_operand(expr.rhs);
    if (is_comparison(*op)) {
        lhs = inspected(lhs);
        rhs = inspected(rhs);
    }

    const sema::TypeRef operand = type_of(expr.lhs);
    const sema::TypeKind operand_kind = kind(body_.types.underlying(operand));

    const bool user_adt = operand_kind == sema::TypeKind::Adt &&
        package_.defs[body_.types.adt_def(operand)].kind != sema::DefKind::Builtin;
    const bool equality = *op == BinaryOp::Eq || *op == BinaryOp::Ne;
    if (operand_kind == sema::TypeKind::Error || (user_adt && !equality)) {
        assign_unsupported(dest, dest_type, id, "an operator on this type");
        return;
    }

    const sema::TypeRef result = type_of(id);
    if (is_checkable(*op) && is_checked_type(operand)) {
        if (constant_shift_safe(*op, rhs, operand)) {
            assign(dest, dest_type, Binary{.op = *op, .lhs = lhs, .rhs = rhs}, result, span);
            return;
        }
        if (result == dest_type) {
            emit_checked(*op, lhs, rhs, dest, span);
            return;
        }

        const LocalId temp = new_temp(result);
        emit_checked(*op, lhs, rhs, builder_.place(temp), span);
        assign(dest, dest_type, Use{.operand = move_of(builder_.place(temp))}, result, span);
        return;
    }

    assign(dest, dest_type, Binary{.op = *op, .lhs = lhs, .rhs = rhs}, result, span);
}

void FunctionLowerer::emit_operator(
    sema::DefId method,
    const sema::FnSig& sig,
    const Operand& receiver,
    const Operand& argument,
    sema::TypeRef receiver_type,
    sema::TypeRef argument_type,
    sema::TypeRef ret,
    const Place& dest,
    sema::TypeRef dest_type,
    base::Span span
) {
    const std::array<sema::TypeRef, 1> given{argument_type};
    const List<TypeArg> type_args = infer_type_args(sig, given, ret, {}, receiver_type);

    const std::array<Operand, 2> operands{receiver, argument};
    const PreparedCall call{
        .callee = Callee{.kind = CalleeKind::Direct, .def = method, .type_args = type_args},
        .args = builder_.add_operands(operands),
        .ret = ret,
    };

    emit_call(call, dest, dest_type, span);
}

void FunctionLowerer::lower_operator_into(
    const Place& dest,
    sema::TypeRef dest_type,
    front::ExprId id,
    const front::BinaryExpr& expr,
    sema::DefId method
) {
    const base::Span span = span_of(id);
    const sema::FnSig* sig = typed_.sigs.fn(method);
    if (sig == nullptr) {
        assign_unsupported(dest, dest_type, id, "an operator on this type");
        return;
    }

    front::ExprId receiver = expr.lhs;
    front::ExprId argument = expr.rhs;

    switch (expr.op) {
    case front::BinaryOp::Gt:
    case front::BinaryOp::Ge:
        receiver = expr.rhs;
        argument = expr.lhs;
        break;
    default:
        break;
    }

    const bool comparison = expr.op == front::BinaryOp::Lt || expr.op == front::BinaryOp::Le ||
        expr.op == front::BinaryOp::Gt || expr.op == front::BinaryOp::Ge;
    const bool equality = expr.op == front::BinaryOp::Eq || expr.op == front::BinaryOp::Ne;

    const Operand left = receiver_operand(receiver, *sig);
    const Operand right =
        (comparison || equality) ? receiver_operand(argument, *sig) : lower_operand(argument);
    const sema::TypeRef ret = type_of(id);
    if (expr.op == front::BinaryOp::Ne) {
        const LocalId temp = new_temp(ret);
        emit_operator(
            method,
            *sig,
            left,
            right,
            type_of(receiver),
            type_of(argument),
            ret,
            builder_.place(temp),
            ret,
            span
        );
        const Operand result = operand_of(builder_.place(temp), ret);
        assign(dest, dest_type, Unary{.op = UnaryOp::Not, .operand = result}, ret, span);
        return;
    }

    emit_operator(
        method,
        *sig,
        left,
        right,
        type_of(receiver),
        type_of(argument),
        ret,
        dest,
        dest_type,
        span
    );
}

void FunctionLowerer::lower_assign(
    front::ExprId id,
    const front::BinaryExpr& expr,
    base::Span span
) {
    const sema::TypeRef target_type = type_of(expr.lhs);

    if (expr.op == front::BinaryOp::Assign) {
        const Operand value = lower_operand_as(expr.rhs, target_type);
        const Place place = lower_place(expr.lhs);
        if (copy_.needs_release(target_type) && !through_raw_deref(place)) {
            emit_overwrite_release(place, target_type, span);
        }
        builder_.emit(span, Assign{.dest = place, .value = Use{.operand = value}});
        return;
    }

    if (const sema::DefId method = facts_.methods[id.value]; method.valid()) {
        const sema::FnSig* sig = typed_.sigs.fn(method);
        if (sig == nullptr) {
            report_unsupported(span, "this assignment");
            return;
        }

        const Place place = lower_place(expr.lhs);
        const Operand receiver = operand_of(place, target_type);
        const Operand argument = lower_operand(expr.rhs);
        emit_operator(
            method,
            *sig,
            receiver,
            argument,
            target_type,
            type_of(expr.rhs),
            target_type,
            place,
            target_type,
            span
        );
        return;
    }

    const std::optional<BinaryOp> op = plain_op(expr.op);
    const Operand rhs = lower_operand(expr.rhs);
    if (!op) {
        report_unsupported(span, "this assignment");
        return;
    }

    const Place place = lower_place(expr.lhs);
    const Operand current = operand_of(place, target_type);
    emit_arith(*op, current, rhs, target_type, place, span);
}

void FunctionLowerer::lower_logical_into(
    const Place& dest,
    sema::TypeRef dest_type,
    front::ExprId id
) {
    const base::Span span = span_of(id);
    const BlockId yes = builder_.new_block();
    const BlockId no = builder_.new_block();
    const BlockId join = builder_.new_block();

    lower_branch(id, yes, no);

    const sema::TypeRef boolean = primitive(sema::TypeKind::Bool);
    if (builder_.enter(yes)) {
        assign(dest, dest_type, Use{.operand = bool_operand(true)}, boolean, span);
        builder_.terminate(span, Goto{.target = join});
    }
    if (builder_.enter(no)) {
        assign(dest, dest_type, Use{.operand = bool_operand(false)}, boolean, span);
        builder_.terminate(span, Goto{.target = join});
    }
    static_cast<void>(builder_.enter(join));
}

void FunctionLowerer::lower_branch(
    front::ExprId condition,
    BlockId then_block,
    BlockId else_block
) {
    if (!live()) {
        return;
    }

    const DepthGuard guard(*this);
    const front::Expr& expr = ast_.exprs[condition];
    if (!guard.ok()) {
        report(lower_error::depth, expr.span, "expression nesting is too deep to lower");
        return;
    }

    if (const auto* binary = std::get_if<front::BinaryExpr>(&expr.data)) {
        const bool is_and = binary->op == front::BinaryOp::And;
        if (is_and || binary->op == front::BinaryOp::Or) {
            const BlockId middle = builder_.new_block();
            lower_branch(binary->lhs, is_and ? middle : then_block, is_and ? else_block : middle);
            if (builder_.enter(middle)) {
                lower_branch(binary->rhs, then_block, else_block);
            }
            return;
        }
    }

    const auto* unary = std::get_if<front::UnaryExpr>(&expr.data);
    if (unary != nullptr && unary->op == front::UnaryOp::Not) {
        lower_branch(unary->operand, else_block, then_block);
        return;
    }

    const Operand value = lower_operand(condition);
    builder_.terminate(
        expr.span,
        Branch{.condition = value, .then_block = then_block, .else_block = else_block}
    );
}

void FunctionLowerer::lower_unary_into(
    const Place& dest,
    sema::TypeRef dest_type,
    front::ExprId id,
    const front::UnaryExpr& expr
) {
    const base::Span span = span_of(id);
    const sema::TypeRef result = type_of(id);

    switch (expr.op) {
    case front::UnaryOp::Negate: {
        Constant constant;
        if (folded_literal(id, constant)) {
            const Operand operand = builder_.constant_operand(constant);
            assign(dest, dest_type, Use{.operand = operand}, result, span);
            return;
        }

        const Operand operand = lower_operand(expr.operand);
        const sema::TypeKind result_kind = kind(body_.types.underlying(result));
        if (sema::is_float(result_kind) || result_kind == sema::TypeKind::Param) {
            assign(dest, dest_type, Unary{.op = UnaryOp::Negate, .operand = operand}, result, span);
            return;
        }

        const LocalId temp = new_temp(result);
        emit_checked(BinaryOp::Sub, int_operand(0, result), operand, builder_.place(temp), span);
        assign(dest, dest_type, Use{.operand = move_of(builder_.place(temp))}, result, span);
        return;
    }
    case front::UnaryOp::Not:
    case front::UnaryOp::BitNot: {
        const Operand operand = lower_operand(expr.operand);
        const UnaryOp op = expr.op == front::UnaryOp::Not ? UnaryOp::Not : UnaryOp::BitNot;
        assign(dest, dest_type, Unary{.op = op, .operand = operand}, result, span);
        return;
    }
    case front::UnaryOp::Deref: {
        const Place place = lower_place(id);
        assign(dest, dest_type, Use{.operand = operand_of(place, result)}, result, span);
        return;
    }
    case front::UnaryOp::AddrOf:
    case front::UnaryOp::AddrOfMut:
    case front::UnaryOp::AddrOfRawMut: {
        const Place place = is_place_expr(expr.operand) ? lower_place(expr.operand)
                                                        : builder_.place(materialize(expr.operand));

        BorrowKind borrow = BorrowKind::Shared;
        if (expr.op == front::UnaryOp::AddrOfMut) {
            borrow = BorrowKind::Mut;
        } else if (expr.op == front::UnaryOp::AddrOfRawMut) {
            borrow = BorrowKind::Raw;
        }

        assign(dest, dest_type, Borrow{.kind = borrow, .place = place}, result, span);
        return;
    }
    }
}

void FunctionLowerer::lower_cast_into(
    const Place& dest,
    sema::TypeRef dest_type,
    front::ExprId id,
    const front::CastExpr& expr
) {
    const base::Span span = span_of(id);
    const Operand operand = lower_operand(expr.operand);
    const sema::TypeRef from = type_of(expr.operand);
    const sema::TypeRef to = type_of(id);

    if (from == to) {
        assign(dest, dest_type, Use{.operand = operand}, to, span);
        return;
    }

    const sema::TypeRef from_value = body_.types.underlying(from);
    const sema::TypeRef to_value = body_.types.underlying(to);
    if (from_value == to_value) {
        assign(
            dest,
            dest_type,
            Cast{.kind = CastKind::Coerce, .operand = operand, .target = to},
            to,
            span
        );
        return;
    }

    const std::optional<CastKind> cast = cast_kind(kind(from_value), kind(to_value));
    if (!cast) {
        assign_unsupported(dest, dest_type, id, "this cast");
        return;
    }

    if (*cast == CastKind::IntToInt && narrows(kind(from_value), kind(to_value)) &&
        !fits_statically(operand, kind(from_value), kind(to_value))) {
        lower_checked_int_cast(dest, dest_type, operand, from, to, span);
        return;
    }

    assign(dest, dest_type, Cast{.kind = *cast, .operand = operand, .target = to}, to, span);
}

bool FunctionLowerer::fits_statically(
    const Operand& operand,
    sema::TypeKind from,
    sema::TypeKind to
) const {
    if (operand.kind != OperandKind::Constant) {
        return false;
    }

    const Constant& constant = body_.constant(operand.constant);
    return constant.kind == ConstKind::Int && constant_fits(constant.bits, from, to);
}

void FunctionLowerer::emit_guard(const Operand& condition, base::Span span) {
    const BlockId next = builder_.new_block();
    builder_.terminate(
        span,
        Branch{
            .condition = condition,
            .then_block = next,
            .else_block = builder_.trap_block(TrapKind::CastRange),
        }
    );
    static_cast<void>(builder_.enter(next));
}

void FunctionLowerer::lower_checked_int_cast(
    const Place& dest,
    sema::TypeRef dest_type,
    const Operand& operand,
    sema::TypeRef from,
    sema::TypeRef to,
    base::Span span
) {
    const sema::TypeRef from_value = body_.types.underlying(from);
    const sema::TypeRef to_value = body_.types.underlying(to);
    const bool from_signed = sema::is_signed(kind(from_value));
    const bool to_signed = sema::is_signed(kind(to_value));
    const sema::TypeRef boolean = primitive(sema::TypeKind::Bool);

    const LocalId converted = new_temp(to);
    assign(
        builder_.place(converted),
        to,
        Cast{.kind = CastKind::IntToInt, .operand = operand, .target = to},
        to,
        span
    );

    const auto compare = [&](BinaryOp op, const Operand& lhs, const Operand& rhs) {
        const LocalId result = new_temp(boolean);
        builder_.emit(
            span,
            Assign{
                .dest = builder_.place(result),
                .value = Binary{.op = op, .lhs = lhs, .rhs = rhs},
            }
        );
        emit_guard(operand_of(builder_.place(result), boolean), span);
    };

    if (sema::integer_bits(kind(to_value)) < sema::integer_bits(kind(from_value))) {
        const LocalId back = new_temp(from);
        assign(
            builder_.place(back),
            from,
            Cast{
                .kind = CastKind::IntToInt,
                .operand = operand_of(builder_.place(converted), to),
                .target = from,
            },
            from,
            span
        );
        compare(BinaryOp::Eq, operand_of(builder_.place(back), from), operand);
    }

    if (from_signed && !to_signed) {
        compare(BinaryOp::Ge, operand, int_operand(0, from));
    } else if (!from_signed && to_signed) {
        compare(BinaryOp::Ge, operand_of(builder_.place(converted), to), int_operand(0, to));
    }

    assign(dest, dest_type, Use{.operand = move_of(builder_.place(converted))}, to, span);
}

}
