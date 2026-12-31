#include <format>
#include <variant>

#include "verify/verifier.hpp"

namespace mosaic::mir {

std::optional<sema::TypeRef> Verifier::rvalue_type(const Rvalue& value) const {
    constexpr sema::TypeRef boolean = sema::TypeTable::primitive(sema::TypeKind::Bool);

    return std::visit(
        [&](const auto& data) -> std::optional<sema::TypeRef> {
            using T = std::decay_t<decltype(data)>;

            if constexpr (std::is_same_v<T, Use> || std::is_same_v<T, Unary>) {
                return operand_type(data.operand);
            } else if constexpr (std::is_same_v<T, Binary>) {
                return is_comparison(data.op) ? boolean : operand_type(data.lhs);
            } else if constexpr (std::is_same_v<T, Cast>) {
                return data.target;
            } else if constexpr (
                std::is_same_v<T, Aggregate> || std::is_same_v<T, ArrayRepeat> ||
                std::is_same_v<T, Zero>
            ) {
                return data.type;
            } else if constexpr (std::is_same_v<T, ConstGeneric>) {
                return sema::TypeTable::primitive(sema::TypeKind::Usize);
            } else if constexpr (std::is_same_v<T, Discriminant>) {
                return sema::TypeTable::primitive(sema::TypeKind::Isize);
            } else if constexpr (
                std::is_same_v<T, Len> || std::is_same_v<T, SizeOf> || std::is_same_v<T, AlignOf>
            ) {
                return sema::TypeTable::primitive(sema::TypeKind::Usize);
            } else if constexpr (std::is_same_v<T, EarlyPending>) {
                return boolean;
            } else if constexpr (
                std::is_same_v<T, EarlySet> || std::is_same_v<T, EarlyEnter> ||
                std::is_same_v<T, EarlyLeave> || std::is_same_v<T, SetTrapHandler>
            ) {
                return sema::TypeTable::primitive(sema::TypeKind::Void);
            } else if constexpr (std::is_same_v<T, Atomic>) {
                return data.op == AtomicOp::Store ? sema::TypeTable::primitive(sema::TypeKind::Void)
                                                  : data.type;
            } else if constexpr (std::is_same_v<T, RawMemory>) {
                return data.op == RawMemoryOp::Read
                    ? data.type
                    : sema::TypeTable::primitive(sema::TypeKind::Void);
            } else if constexpr (std::is_same_v<T, Thread>) {
                if (data.op == ThreadOp::Spawn) {
                    return sema::TypeTable::primitive(sema::TypeKind::Usize);
                }
                if (data.op == ThreadOp::Detach) {
                    return sema::TypeTable::primitive(sema::TypeKind::Void);
                }
                return data.result_type;
            } else if constexpr (std::is_same_v<T, Channel>) {
                if (data.op == ChannelOp::Create) {
                    return sema::TypeTable::primitive(sema::TypeKind::Usize);
                }
                if (data.op == ChannelOp::Send || data.op == ChannelOp::Recv) {
                    return std::nullopt;
                }
                return sema::TypeTable::primitive(sema::TypeKind::Void);
            } else {
                return std::nullopt;
            }
        },
        value
    );
}

void Verifier::check_assign(const Assign& assign) {
    check_place(assign.dest);
    if (!valid_local(assign.dest.local)) {
        return;
    }

    const sema::TypeRef dest = place_type(assign.dest);

    std::visit(
        [&](const auto& data) {
            using T = std::decay_t<decltype(data)>;

            if constexpr (std::is_same_v<T, Binary>) {
                check_operand(data.lhs);
                check_operand(data.rhs);
                if (!is_comparison(data.op) && !is_checkable(data.op) &&
                    !same(operand_type(data.lhs), operand_type(data.rhs))) {
                    fail("binary operands have different types");
                }
            } else if constexpr (
                std::is_same_v<T, Use> || std::is_same_v<T, Unary> || std::is_same_v<T, Cast> ||
                std::is_same_v<T, CStringRaw>
            ) {
                check_operand(data.operand);
            } else if constexpr (std::is_same_v<T, Aggregate>) {
                for (const Operand& item : body_.operands_of(data.operands)) {
                    check_operand(item);
                }
            } else if constexpr (std::is_same_v<T, ArrayRepeat>) {
                check_operand(data.value);
                if (kind(dest) != sema::TypeKind::Array) {
                    fail("array repeat destination is not an array");
                } else if (!same(operand_type(data.value), body_.types.element(dest))) {
                    fail("array repeat value type differs from the element type");
                }
            } else if constexpr (std::is_same_v<T, ConstGeneric>) {
                if (!sema::is_integer(kind(dest))) {
                    fail("const generic value destination is not an integer");
                }
            } else if constexpr (std::is_same_v<T, Borrow>) {
                check_place(data.place);
                const sema::TypeKind dest_kind = kind(dest);
                const bool shape = data.kind == BorrowKind::Shared
                    ? dest_kind == sema::TypeKind::Ref
                    : data.kind == BorrowKind::Mut ? dest_kind == sema::TypeKind::RefMut
                                                   : dest_kind == sema::TypeKind::Raw;
                if (!shape || !same(body_.types.inner(dest), place_type(data.place))) {
                    fail("borrow result type does not match the borrowed place");
                }
            } else if constexpr (std::is_same_v<T, Discriminant> || std::is_same_v<T, Len>) {
                check_place(data.place);
            } else if constexpr (std::is_same_v<T, Subslice>) {
                check_place(data.place);
                check_operand(data.lower);
                check_operand(data.upper);
            } else if constexpr (std::is_same_v<T, ViewParts>) {
                check_operand(data.pointer);
                check_operand(data.length);
            } else if constexpr (std::is_same_v<T, EarlyEnter>) {
                check_operand(data.flag);
                check_operand(data.slot);
                check_place(data.previous_flag);
                check_place(data.previous_slot);
            } else if constexpr (std::is_same_v<T, EarlyLeave>) {
                check_place(data.previous_flag);
                check_place(data.previous_slot);
            } else if constexpr (std::is_same_v<T, SetTrapHandler>) {
                check_operand(data.handler);
            } else if constexpr (std::is_same_v<T, Atomic>) {
                check_operand(data.pointer);
                if (data.op == AtomicOp::CompareExchange) {
                    check_operand(data.expected);
                }
                if (data.op != AtomicOp::Load) {
                    check_operand(data.value);
                }
            } else if constexpr (std::is_same_v<T, RawMemory>) {
                check_operand(data.pointer);
                if (data.op != RawMemoryOp::Read) {
                    check_operand(data.value);
                }
                if (data.op == RawMemoryOp::Copy) {
                    check_operand(data.count);
                }
            } else if constexpr (std::is_same_v<T, Thread>) {
                if (data.op == ThreadOp::Spawn) {
                    check_operand(data.entry);
                } else {
                    check_operand(data.handle);
                }
            } else if constexpr (std::is_same_v<T, Channel>) {
                switch (data.op) {
                case ChannelOp::Create:
                    check_operand(data.buffer);
                    check_operand(data.capacity);
                    check_operand(data.allocator);
                    check_operand(data.release);
                    break;
                case ChannelOp::Send:
                    check_operand(data.handle);
                    check_operand(data.value);
                    break;
                case ChannelOp::Recv:
                case ChannelOp::CloseSender:
                case ChannelOp::CloseReceiver:
                case ChannelOp::CloneSender:
                    check_operand(data.handle);
                    break;
                }
            }
        },
        assign.value
    );

    const std::optional<sema::TypeRef> actual = rvalue_type(assign.value);
    if (actual && !same(*actual, dest)) {
        fail("assigned value type differs from the destination type");
    }
}

void Verifier::check_call(const Call& call) {
    check_place(call.dest);
    for (const Operand& arg : body_.operands_of(call.args)) {
        check_operand(arg);
    }

    if (call.callee.kind == CalleeKind::Indirect) {
        check_operand(call.callee.value);
        const sema::TypeKind callee = kind(operand_type(call.callee.value));
        const bool callable = callee == sema::TypeKind::Fn || callee == sema::TypeKind::FnOnce ||
            callee == sema::TypeKind::Param || callee == sema::TypeKind::Closure;
        if (!callable) {
            fail("indirect call through a non-function value");
        }
        return;
    }

    const sema::FnSig* sig = env_.typed.sigs.fn(call.callee.def);
    if (sig == nullptr && env_.package.defs[call.callee.def].kind == sema::DefKind::Builtin) {
        return;
    }
    if (sig == nullptr) {
        fail("call to an unknown function");
        return;
    }

    const auto params = env_.typed.types.args(sig->type);
    const std::size_t receiver = sig->receiver != front::Receiver::None ? 1 : 0;
    const auto args = body_.operands_of(call.args);
    const std::size_t fixed = params.size() + receiver;

    if (sig->is_c_variadic) {
        if (args.size() < fixed) {
            fail(
                std::format(
                    "a C variadic call passes {} arguments, expected at least {}",
                    args.size(),
                    fixed
                )
            );
            return;
        }
    } else if (args.size() != fixed) {
        fail(std::format("call passes {} arguments, expected {}", args.size(), fixed));
        return;
    }

    if (!call.callee.type_args.empty() || !sig->generics.empty()) {
        return;
    }

    const bool interface_method =
        sig->owner.valid() && env_.package.defs[sig->owner].kind == sema::DefKind::Interface;
    if (interface_method) {
        return;
    }

    for (std::size_t i = 0; i < params.size(); ++i) {
        if (!same(operand_type(args[i + receiver]), params[i])) {
            fail(std::format("argument {} has the wrong type", i));
        }
    }

    if (sig->is_c_variadic) {
        for (std::size_t i = fixed; i < args.size(); ++i) {
            const sema::TypeKind argument = kind(operand_type(args[i]));
            const bool allowed = sema::is_numeric(argument) || argument == sema::TypeKind::Bool ||
                argument == sema::TypeKind::Char || argument == sema::TypeKind::Raw ||
                argument == sema::TypeKind::Ref || argument == sema::TypeKind::RefMut ||
                argument == sema::TypeKind::Fn || argument == sema::TypeKind::FnOnce ||
                argument == sema::TypeKind::Param;
            if (!allowed) {
                fail(std::format("C variadic argument {} is not a scalar or pointer", i));
            }
        }
    }
    if (call.target.valid() && !same(place_type(call.dest), env_.typed.types.ret(sig->type))) {
        fail("call destination type differs from the return type");
    }
}

void Verifier::check_checked(const Checked& checked) {
    check_place(checked.dest);
    check_operand(checked.lhs);
    check_operand(checked.rhs);

    if (!is_checkable(checked.op)) {
        fail("checked operation is not an arithmetic operator");
        return;
    }

    const sema::TypeKind lhs = kind(body_.types.underlying(operand_type(checked.lhs)));
    if (!sema::is_integer(lhs) && lhs != sema::TypeKind::Param && lhs != sema::TypeKind::Error) {
        fail("checked operation on a non-integer type");
    }

    const bool shift = checked.op == BinaryOp::Shl || checked.op == BinaryOp::Shr;
    if (!shift && !same(operand_type(checked.lhs), operand_type(checked.rhs))) {
        fail("checked operands have different types");
    }
    if (valid_local(checked.dest.local) &&
        !same(place_type(checked.dest), operand_type(checked.lhs))) {
        fail("checked result type differs from the operand type");
    }
    if (valid_block(checked.trap) &&
        !std::holds_alternative<Trap>(body_.block(checked.trap).terminator.data)) {
        fail("checked trap edge must reach a trap block");
    }
}

void Verifier::check_terminator(const Terminator& terminator) {
    const sema::TypeRef boolean = sema::TypeTable::primitive(sema::TypeKind::Bool);

    std::visit(
        [&](const auto& data) {
            using T = std::decay_t<decltype(data)>;

            if constexpr (std::is_same_v<T, Branch>) {
                check_operand(data.condition);
                if (!same(operand_type(data.condition), boolean)) {
                    fail("branch condition is not bool");
                }
            } else if constexpr (std::is_same_v<T, Switch>) {
                check_operand(data.discriminant);
                const sema::TypeKind type = kind(operand_type(data.discriminant));
                const bool scalar = sema::is_integer(type) || type == sema::TypeKind::Bool ||
                    type == sema::TypeKind::Char;
                if (!scalar) {
                    fail("switch discriminant is not a scalar");
                }

                const auto arms = body_.cases[data.cases];
                for (std::size_t i = 0; i < arms.size(); ++i) {
                    for (std::size_t j = i + 1; j < arms.size(); ++j) {
                        if (arms[i].value == arms[j].value) {
                            fail("switch has duplicate case values");
                        }
                    }
                }
            } else if constexpr (std::is_same_v<T, Call>) {
                check_call(data);
            } else if constexpr (std::is_same_v<T, Checked>) {
                check_checked(data);
            }
        },
        terminator.data
    );
}

void Verifier::check_statement(const Statement& statement) {
    std::visit(
        [&](const auto& data) {
            using T = std::decay_t<decltype(data)>;

            if constexpr (std::is_same_v<T, Assign>) {
                check_assign(data);
            } else if constexpr (std::is_same_v<T, ObligationEvent>) {
                if (!data.id.valid() || data.id.value >= body_.obligations.size()) {
                    fail("obligation id is out of range");
                }
            } else {
                check_place(data.place);
            }
        },
        statement.data
    );
}

}
