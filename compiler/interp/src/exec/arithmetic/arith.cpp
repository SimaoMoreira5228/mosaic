#include <cmath>
#include <format>

#include "exec/arithmetic/numeric.hpp"
#include "exec/machine.hpp"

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

std::string_view operator_method(mir::BinaryOp op) {
    switch (op) {
    case mir::BinaryOp::Add:
        return "add";
    case mir::BinaryOp::Sub:
        return "sub";
    case mir::BinaryOp::Mul:
        return "mul";
    case mir::BinaryOp::Div:
        return "div";
    case mir::BinaryOp::Rem:
        return "rem";
    case mir::BinaryOp::Lt:
    case mir::BinaryOp::Gt:
        return "lt";
    case mir::BinaryOp::Le:
    case mir::BinaryOp::Ge:
        return "le";
    default:
        return {};
    }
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

    const sema::TypeKind kind = types_.kind(lhs.type);
    const bool user_adt = kind == sema::TypeKind::Adt &&
        program_.env().package.defs[sema::DefId{types_.node(lhs.type).a}].kind !=
            sema::DefKind::Builtin;
    const bool ordering = binary.op == mir::BinaryOp::Lt || binary.op == mir::BinaryOp::Le ||
        binary.op == mir::BinaryOp::Gt || binary.op == mir::BinaryOp::Ge;
    if (user_adt && (!mir::is_comparison(binary.op) || ordering) &&
        eval_operator(binary.op, lhs, rhs, dest, mir::BlockId::none)) {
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

    const sema::TypeKind kind = types_.kind(lhs.type);
    const bool user_adt = kind == sema::TypeKind::Adt &&
        program_.env().package.defs[sema::DefId{types_.node(lhs.type).a}].kind !=
            sema::DefKind::Builtin;
    if (user_adt && eval_operator(checked.op, lhs, rhs, dest, checked.target.value)) {
        return true;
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
        kind == sema::TypeKind::RefMut || kind == sema::TypeKind::Raw ||
        sema::is_fn_signature(kind);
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

    const bool text = kind == sema::TypeKind::String || kind == sema::TypeKind::StringView ||
        kind == sema::TypeKind::ByteView;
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

bool Machine::eval_operator(
    mir::BinaryOp op,
    const Loc& lhs,
    const Loc& rhs,
    Loc dest,
    std::uint32_t resume
) {
    const std::string_view name = operator_method(op);
    if (name.empty() || types_.kind(lhs.type) != sema::TypeKind::Adt) {
        return false;
    }

    const mir::Env& env = program_.env();
    const auto symbol = env.interner.find(name);
    if (!symbol) {
        return false;
    }

    const sema::DefId adt{types_.node(lhs.type).a};
    if (env.package.defs[adt].kind == sema::DefKind::Builtin) {
        return false;
    }

    const sema::DefId method = env.package.members.find(adt, *symbol);
    if (!method.valid()) {
        return false;
    }

    const std::uint32_t body = program_.body_of(method);
    if (body == no_body) {
        return false;
    }

    call_subst_.clear();
    const sema::AdtInfo* info = env.typed.adts.find(adt);
    const std::span<const std::uint32_t> words = types_.words(lhs.type);
    for (std::uint32_t i = 0; info != nullptr && i < info->param_count && i < words.size(); ++i) {
        call_subst_.push_back(
            SubstEntry{.unit = info->unit, .index = info->param_base + i, .type = RType{words[i]}}
        );
    }

    if (!push_frame(body, call_subst_, dest.address, resume)) {
        return false;
    }

    const Frame callee = frames_.back();
    const Plan& callee_plan = plans_.plan(callee.plan);
    const bool swap = op == mir::BinaryOp::Gt || op == mir::BinaryOp::Ge;
    const Loc& first = swap ? rhs : lhs;
    const Loc& second = swap ? lhs : rhs;

    const auto store_argument = [&](std::uint32_t index, const Loc& value) {
        const LocalSlot& slot = plans_.local(callee_plan, index);
        const sema::TypeKind type = types_.kind(slot.type);
        if (type == sema::TypeKind::Ref || type == sema::TypeKind::RefMut) {
            memory_.store<std::uint64_t>(callee.base + slot.offset, value.address);
        } else {
            memory_.copy(callee.base + slot.offset, value.address, layouts_.size_of(slot.type));
        }
        states_[callee.states + index] = LocalState::Init;
    };

    store_argument(1, first);
    store_argument(2, second);
    sync();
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

    if (unary.op == mir::UnaryOp::Sqrt && sema::is_float(kind)) {
        store_float(dest, std::sqrt(load_float(operand)));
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
