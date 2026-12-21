#pragma once

#include <cstdint>
#include <variant>

#include "ids.hpp"
#include "ir/mir_ids.hpp"
#include "ir/operand.hpp"
#include "ir/place.hpp"
#include "ir/rvalue.hpp"
#include "span.hpp"

namespace mosaic::mir {

enum class TrapKind : std::uint8_t {
    Overflow,
    BoundsCheck,
    SliceRange,
    AssertFailed,
    Unreachable,
    CastRange,
};

inline constexpr std::size_t trap_kind_count = 6;

enum class CalleeKind : std::uint8_t {
    Direct,
    Indirect,
};

struct Callee {
    CalleeKind kind = CalleeKind::Direct;
    sema::DefId def = {};
    List<TypeArg> type_args = {};
    Operand value = {};
    sema::TypeRef self_type = {};
};

struct Unterminated {};

struct Goto {
    BlockId target;
};

struct Branch {
    Operand condition;
    BlockId then_block;
    BlockId else_block;
};

struct SwitchCase {
    std::uint64_t value = 0;
    BlockId target;
};

struct Switch {
    Operand discriminant;
    List<SwitchCase> cases;
    BlockId otherwise;
};

struct Return {};

struct Call {
    Callee callee;
    List<Operand> args;
    Place dest;
    BlockId target;
};

struct Checked {
    BinaryOp op = BinaryOp::Add;
    Operand lhs;
    Operand rhs;
    Place dest;
    BlockId target;
    BlockId trap;
};

struct Trap {
    TrapKind kind = TrapKind::Overflow;
};

struct Unreachable {};

using TerminatorData =
    std::variant<Unterminated, Goto, Branch, Switch, Return, Call, Checked, Trap, Unreachable>;

struct Terminator {
    base::Span span;
    TerminatorData data;
};

}
