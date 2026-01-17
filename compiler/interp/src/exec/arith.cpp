#include <format>

#include "exec/machine.hpp"
#include "exec/numeric.hpp"

namespace mosaic::interp {

namespace {

std::string_view verb_of(mir::BinaryOp op) {
    switch (op) {
    case mir::BinaryOp::Add:
        return "add";
    case mir::BinaryOp::Sub:
        return "subtract";
    case mir::BinaryOp::Mul:
        return "multiply";
    case mir::BinaryOp::Div:
        return "divide";
    case mir::BinaryOp::Rem:
        return "calculate the remainder";
    case mir::BinaryOp::Shl:
        return "shift left";
    case mir::BinaryOp::Shr:
        return "shift right";
    default:
        return "compute";
    }
}

std::string describe(mir::BinaryOp op, Arith result) {
    if (result == Arith::DivideByZero) {
        const bool remainder = op == mir::BinaryOp::Rem;
        return remainder ? "attempt to calculate the remainder with a divisor of zero"
                         : "attempt to divide by zero";
    }
    return std::format("attempt to {} with overflow", verb_of(op));
}

IntSpec spec_of(sema::TypeKind kind, std::uint32_t size) {
    if (sema::is_integer(kind)) {
        return int_spec(kind);
    }
    return IntSpec{.bits = size * 8, .is_signed = false};
}

}

void Machine::eval_binary(const mir::Binary& binary, Loc dest) {
    const Loc lhs = operand_loc(binary.lhs, 0);
    if (!lhs.ok) {
        return;
    }

    const Loc rhs = operand_loc(binary.rhs, 1);
    if (!rhs.ok) {
        return;
    }

    bool handled = false;
    if (mir::is_comparison(binary.op)) {
        handled = eval_compare(binary.op, lhs, rhs, dest);
    } else if (sema::is_float(types_.kind(lhs.type))) {
        handled = eval_float_binary(binary.op, lhs, rhs, dest);
    } else {
        handled = eval_int_binary(binary.op, lhs, rhs, dest, false);
    }

    if (!handled && running()) {
        fault("E-INTERP-OPERATOR", "this operator is not defined for the operand types");
    }
}

bool Machine::apply_checked(const mir::Checked& checked, Loc dest) {
    const Loc lhs = operand_loc(checked.lhs, 0);
    if (!lhs.ok) {
        return false;
    }

    const Loc rhs = operand_loc(checked.rhs, 1);
    if (!rhs.ok) {
        return false;
    }

    bool handled = false;
    if (sema::is_float(types_.kind(lhs.type))) {
        handled = eval_float_binary(checked.op, lhs, rhs, dest);
    } else {
        handled = eval_int_binary(checked.op, lhs, rhs, dest, true);
    }

    if (!handled && running() && reason_.empty()) {
        fault("E-INTERP-OPERATOR", "this operator is not defined for the operand types");
    }
    return handled;
}

bool Machine::eval_float_binary(mir::BinaryOp op, const Loc& lhs, const Loc& rhs, Loc dest) {
    const bool arithmetic = op == mir::BinaryOp::Add || op == mir::BinaryOp::Sub ||
        op == mir::BinaryOp::Mul || op == mir::BinaryOp::Div || op == mir::BinaryOp::Rem;
    if (!arithmetic) {
        return false;
    }

    const sema::TypeKind kind = types_.kind(lhs.type);
    if (kind == sema::TypeKind::F32 || kind == sema::TypeKind::CFloat) {
        const auto a = static_cast<float>(load_float(lhs));
        const auto b = static_cast<float>(load_float(rhs));
        store_float(dest, static_cast<double>(float_arith(op, a, b)));
        return true;
    }

    store_float(dest, float_arith(op, load_float(lhs), load_float(rhs)));
    return true;
}

bool Machine::eval_int_binary(
    mir::BinaryOp op,
    const Loc& lhs,
    const Loc& rhs,
    Loc dest,
    bool checked
) {
    const sema::TypeKind kind = types_.kind(lhs.type);
    const bool integral = sema::is_integer(kind) || kind == sema::TypeKind::Bool;
    if (!integral) {
        return false;
    }

    const IntSpec spec = spec_of(kind, layouts_.size_of(lhs.type));
    const bool shift = op == mir::BinaryOp::Shl || op == mir::BinaryOp::Shr;
    const std::uint64_t left = load_scalar(lhs);

    std::uint64_t right = load_scalar(rhs);
    if (shift) {
        right = load_signed(rhs);

        const auto amount = static_cast<std::int64_t>(right);
        if (amount < 0 || amount >= static_cast<std::int64_t>(spec.bits)) {
            reason_ = describe(op, Arith::Overflow);
            if (!checked) {
                raise(mir::TrapKind::Overflow);
            }
            return false;
        }
    }

    std::uint64_t out = 0;
    const Arith result = checked ? checked_int(op, spec, left, right, out)
                                 : wrapping_int(op, spec, left, right, out);

    if (result != Arith::Ok) {
        reason_ = describe(op, result);
        if (!checked) {
            raise(mir::TrapKind::Overflow);
        }
        return false;
    }

    memory_.store_sized(dest.address, layouts_.size_of(dest.type), out);
    return true;
}

bool Machine::eval_compare(mir::BinaryOp op, const Loc& lhs, const Loc& rhs, Loc dest) {
    const sema::TypeKind kind = types_.kind(lhs.type);

    if (sema::is_float(kind)) {
        store_bool(dest, compare_float(op, load_float(lhs), load_float(rhs)));
        return true;
    }

    const bool scalar = sema::is_integer(kind) || kind == sema::TypeKind::Bool ||
        kind == sema::TypeKind::Char || kind == sema::TypeKind::Ref ||
        kind == sema::TypeKind::RefMut || kind == sema::TypeKind::Raw || kind == sema::TypeKind::Fn;
    if (scalar) {
        const IntSpec spec = spec_of(kind, layouts_.size_of(lhs.type));
        store_bool(dest, compare_int(op, spec, load_scalar(lhs), load_scalar(rhs)));
        return true;
    }

    if (op == mir::BinaryOp::Eq || op == mir::BinaryOp::Ne) {
        const bool same = equal(lhs.type, lhs.address, rhs.address);
        store_bool(dest, op == mir::BinaryOp::Eq ? same : !same);
        return true;
    }

    const bool text = kind == sema::TypeKind::String || kind == sema::TypeKind::StringView;
    if (!text) {
        return false;
    }

    const int sign = order(lhs.type, lhs.address, rhs.address);
    store_bool(
        dest,
        compare_int(op, IntSpec{.bits = 64, .is_signed = true}, static_cast<std::uint64_t>(sign), 0)
    );
    return true;
}

void Machine::eval_unary(const mir::Unary& unary, Loc dest) {
    const Loc operand = operand_loc(unary.operand, 0);
    if (!operand.ok) {
        return;
    }

    const sema::TypeKind kind = types_.kind(operand.type);
    const std::uint32_t size = layouts_.size_of(operand.type);

    if (unary.op == mir::UnaryOp::Not && kind == sema::TypeKind::Bool) {
        store_bool(dest, load_scalar(operand) == 0);
        return;
    }

    if (unary.op == mir::UnaryOp::Negate && sema::is_float(kind)) {
        store_float(dest, -load_float(operand));
        return;
    }

    if (!sema::is_integer(kind)) {
        fault("E-INTERP-OPERATOR", "this operator is not defined for the operand type");
        return;
    }

    const IntSpec spec = int_spec(kind);
    const std::uint64_t value = load_scalar(operand);

    if (unary.op == mir::UnaryOp::Negate) {
        std::uint64_t out = 0;
        if (!negate_int(spec, value, out)) {
            reason_ = "attempt to negate with overflow";
            raise(mir::TrapKind::Overflow);
            return;
        }
        memory_.store_sized(dest.address, size, out);
        return;
    }

    memory_.store_sized(dest.address, size, truncate(~value, spec.bits));
}

}
