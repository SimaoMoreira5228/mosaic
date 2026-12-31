#pragma once

#include <cstdint>
#include <variant>

#include "ast/ids.hpp"
#include "ir/operand.hpp"
#include "ir/place.hpp"
#include "types/core/type.hpp"

namespace mosaic::mir {

enum class BinaryOp : std::uint8_t {
    Add,
    Sub,
    Mul,
    Div,
    Rem,
    BitAnd,
    BitOr,
    BitXor,
    Shl,
    Shr,
    Eq,
    Ne,
    Lt,
    Le,
    Gt,
    Ge,
};

enum class UnaryOp : std::uint8_t {
    Not,
    BitNot,
    Negate,
    Sqrt,
};

enum class CastKind : std::uint8_t {
    IntToInt,
    IntToFloat,
    FloatToInt,
    FloatToFloat,
    BoolToInt,
    CharToInt,
    IntToChar,
    EnumToInt,
    PtrToPtr,
    PtrToInt,
    IntToPtr,
    RefToPtr,
    Coerce,
};

enum class BorrowKind : std::uint8_t {
    Shared,
    Mut,
    Raw,
};

enum class AggregateKind : std::uint8_t {
    Struct,
    Variant,
    Array,
    Closure,
};

struct Use {
    Operand operand;
};

struct Binary {
    BinaryOp op = BinaryOp::Add;
    Operand lhs;
    Operand rhs;
};

struct Unary {
    UnaryOp op = UnaryOp::Not;
    Operand operand;
};

struct Cast {
    CastKind kind = CastKind::IntToInt;
    Operand operand;
    sema::TypeRef target;
};

struct Aggregate {
    AggregateKind kind = AggregateKind::Struct;
    sema::TypeRef type;
    std::uint32_t variant = 0;
    std::uint32_t field = 0;
    List<Operand> operands;
};

struct ArrayRepeat {
    Operand value;
    sema::TypeRef type;
};

struct Borrow {
    BorrowKind kind = BorrowKind::Shared;
    Place place;
};

struct Discriminant {
    Place place;
};

struct Len {
    Place place;
};

struct Subslice {
    Place place;
    Operand lower;
    Operand upper;
    bool is_mut = false;
};

struct ViewParts {
    Operand pointer;
    Operand length;
};

enum class CStringRawOp : std::uint8_t {
    FromRaw,
    AsRaw,
};

struct CStringRaw {
    CStringRawOp op = CStringRawOp::FromRaw;
    Operand operand;
};

struct SizeOf {
    sema::TypeRef type;
};

struct AlignOf {
    sema::TypeRef type;
};

struct Zero {
    sema::TypeRef type;
};

struct ConstGeneric {
    sema::TypeRef type;
};

struct EarlyPending {};

struct EarlySlot {};

struct EarlySet {};

struct EarlyEnter {
    Operand flag;
    Operand slot;
    Place previous_flag;
    Place previous_slot;
};

struct EarlyLeave {
    Place previous_flag;
    Place previous_slot;
};

enum class AtomicOp : std::uint8_t {
    Load,
    Store,
    Swap,
    CompareExchange,
    FetchAdd,
    FetchSub,
    FetchAnd,
    FetchOr,
    FetchXor,
};

struct Atomic {
    AtomicOp op = AtomicOp::Load;
    Operand pointer;
    Operand value;
    Operand expected;
    sema::TypeRef type;
};

enum class RawMemoryOp : std::uint8_t {
    Read,
    Write,
    Copy,
};

struct RawMemory {
    RawMemoryOp op = RawMemoryOp::Read;
    Operand pointer;
    Operand value;
    Operand count;
    sema::TypeRef type;
};

struct SetTrapHandler {
    Operand handler;
};

enum class ThreadOp : std::uint8_t {
    Spawn,
    Join,
    Detach,
};

struct Thread {
    ThreadOp op = ThreadOp::Spawn;
    Operand handle;
    Operand entry;
    sema::TypeRef entry_type;
    sema::TypeRef result_type;
};

enum class ChannelOp : std::uint8_t {
    Create,
    Send,
    Recv,
    CloseSender,
    CloseReceiver,
    CloneSender,
};

struct Channel {
    ChannelOp op = ChannelOp::Create;
    Operand handle;
    Operand value;
    Operand buffer;
    Operand capacity;
    Operand allocator;
    Operand release;
    sema::TypeRef element_type;
    sema::TypeRef allocator_type;
};

struct Unsupported {
    front::ExprId expr;
};

using Rvalue = std::variant<
    Use,
    Binary,
    Unary,
    Cast,
    Aggregate,
    ArrayRepeat,
    Borrow,
    Discriminant,
    Len,
    Subslice,
    ViewParts,
    CStringRaw,
    SizeOf,
    AlignOf,
    Zero,
    ConstGeneric,
    EarlyPending,
    EarlySlot,
    EarlySet,
    EarlyEnter,
    EarlyLeave,
    Atomic,
    RawMemory,
    SetTrapHandler,
    Thread,
    Channel,
    Unsupported>;

[[nodiscard]] constexpr bool is_comparison(BinaryOp op) {
    return op >= BinaryOp::Eq;
}

[[nodiscard]] constexpr bool is_checkable(BinaryOp op) {
    return op <= BinaryOp::Rem || op == BinaryOp::Shl || op == BinaryOp::Shr;
}

}
