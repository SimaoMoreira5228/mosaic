#pragma once

#include <cstdint>
#include <optional>
#include <variant>

#include "ast/ids.hpp"
#include "ast/literal.hpp"
#include "interner.hpp"
#include "span.hpp"

namespace mosaic::front {

enum class UnaryOp : std::uint8_t {
    Negate,
    Not,
    BitNot,
    Deref,
    AddrOf,
    AddrOfMut,
    AddrOfRawMut,
};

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
    And,
    Or,
    Eq,
    Ne,
    Lt,
    Gt,
    Le,
    Ge,
    Assign,
    AddAssign,
    SubAssign,
    MulAssign,
    DivAssign,
    RemAssign,
    BitAndAssign,
    BitOrAssign,
    BitXorAssign,
    ShlAssign,
    ShrAssign,
};

struct LiteralExpr {
    Literal literal;
};

struct NameExpr {
    base::Symbol name;
    List<TypeId> generics;
};

struct SelfExpr {};

struct UnaryExpr {
    UnaryOp op = UnaryOp::Negate;
    ExprId operand;
};

struct BinaryExpr {
    BinaryOp op = BinaryOp::Add;
    ExprId lhs;
    ExprId rhs;
};

struct CastExpr {
    ExprId operand;
    TypeId type;
};

struct CallExpr {
    ExprId callee;
    List<ExprId> args;
    ExprId block;
};

struct MethodCallExpr {
    ExprId receiver;
    base::Symbol name;
    List<TypeId> generics;
    List<ExprId> args;
    ExprId block;
    std::uint32_t name_offset = 0;
};

struct FieldExpr {
    ExprId base;
    base::Symbol name;
    std::uint32_t name_offset = 0;
};

struct IndexExpr {
    ExprId base;
    ExprId index;
};

struct SliceExpr {
    ExprId base;
    ExprId lower;
    ExprId upper;
};

struct FieldInit {
    base::Span span;
    base::Symbol name;
    ExprId value;
    base::Span name_span{};
};

struct StructLiteralExpr {
    ExprId path;
    List<FieldInit> fields;
};

struct TryExpr {
    ExprId operand;
};

struct RangeExpr {
    ExprId lower;
    ExprId upper;
};

struct ArrayExpr {
    List<ExprId> elements;
    ExprId value;
    ExprId count;
    bool repeat = false;
};

struct BlockExpr {
    List<StmtId> statements;
    ExprId tail;
    bool is_unsafe = false;
};

struct ClosureExpr {
    List<base::Symbol> params;
    ExprId body;
    bool is_move = false;
};

struct IfExpr {
    ExprId condition;
    PatternId pattern;
    ExprId then_branch;
    ExprId else_branch;
};

struct MatchArm {
    base::Span span;
    PatternId pattern;
    ExprId guard;
    ExprId body;
};

struct MatchExpr {
    ExprId scrutinee;
    List<MatchArm> arms;
};

struct LoopExpr {
    std::optional<base::Symbol> label;
    ExprId body;
};

struct WhileExpr {
    std::optional<base::Symbol> label;
    ExprId condition;
    PatternId pattern;
    ExprId body;
};

struct ForExpr {
    std::optional<base::Symbol> label;
    PatternId pattern;
    ExprId iterable;
    ExprId body;
};

struct ReturnExpr {
    ExprId value;
};

struct BreakExpr {
    std::optional<base::Symbol> label;
    ExprId value;
};

struct ContinueExpr {
    std::optional<base::Symbol> label;
};

struct ErrorExpr {};

using ExprData = std::variant<
    LiteralExpr,
    NameExpr,
    SelfExpr,
    UnaryExpr,
    BinaryExpr,
    CastExpr,
    CallExpr,
    MethodCallExpr,
    FieldExpr,
    IndexExpr,
    SliceExpr,
    StructLiteralExpr,
    TryExpr,
    RangeExpr,
    ArrayExpr,
    BlockExpr,
    ClosureExpr,
    IfExpr,
    MatchExpr,
    LoopExpr,
    WhileExpr,
    ForExpr,
    ReturnExpr,
    BreakExpr,
    ContinueExpr,
    ErrorExpr>;

struct Expr {
    base::Span span;
    ExprData data;
};

}
