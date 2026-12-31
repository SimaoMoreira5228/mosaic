#include "ast/dump/dumper.hpp"

#include <string_view>
#include <type_traits>
#include <variant>

namespace mosaic::front {

namespace {

std::string_view unary_name(UnaryOp op) {
    switch (op) {
    case UnaryOp::Negate:
        return "neg";
    case UnaryOp::Not:
        return "not";
    case UnaryOp::BitNot:
        return "bitnot";
    case UnaryOp::Deref:
        return "deref";
    case UnaryOp::AddrOf:
        return "ref";
    case UnaryOp::AddrOfMut:
        return "refmut";
    case UnaryOp::AddrOfRawMut:
        return "refrawmut";
    }
    return "?";
}

std::string_view binary_name(BinaryOp op) {
    switch (op) {
    case BinaryOp::Add:
        return "+";
    case BinaryOp::Sub:
        return "-";
    case BinaryOp::Mul:
        return "*";
    case BinaryOp::Div:
        return "/";
    case BinaryOp::Rem:
        return "%";
    case BinaryOp::BitAnd:
        return "&";
    case BinaryOp::BitOr:
        return "|";
    case BinaryOp::BitXor:
        return "^";
    case BinaryOp::Shl:
        return "<<";
    case BinaryOp::Shr:
        return ">>";
    case BinaryOp::And:
        return "&&";
    case BinaryOp::Or:
        return "||";
    case BinaryOp::Eq:
        return "==";
    case BinaryOp::Ne:
        return "!=";
    case BinaryOp::Lt:
        return "<";
    case BinaryOp::Gt:
        return ">";
    case BinaryOp::Le:
        return "<=";
    case BinaryOp::Ge:
        return ">=";
    case BinaryOp::Assign:
        return "=";
    case BinaryOp::AddAssign:
        return "+=";
    case BinaryOp::SubAssign:
        return "-=";
    case BinaryOp::MulAssign:
        return "*=";
    case BinaryOp::DivAssign:
        return "/=";
    case BinaryOp::RemAssign:
        return "%=";
    case BinaryOp::BitAndAssign:
        return "&=";
    case BinaryOp::BitOrAssign:
        return "|=";
    case BinaryOp::BitXorAssign:
        return "^=";
    case BinaryOp::ShlAssign:
        return "<<=";
    case BinaryOp::ShrAssign:
        return ">>=";
    }
    return "?";
}

}

void Dumper::emit(const LiteralExpr& node) {
    name(node.literal.text);
}

void Dumper::emit(const NameExpr& node) {
    name(node.name);
    type_args(node.generics);
}

void Dumper::emit(const SelfExpr&) {
    out_ += "self";
}

void Dumper::emit(const UnaryExpr& node) {
    open(unary_name(node.op));
    child(node.operand);
    close();
}

ExprId Dumper::spine_child(const ExprData& data) {
    return std::visit(
        [](const auto& node) -> ExprId {
            using Node = std::decay_t<decltype(node)>;
            if constexpr (std::is_same_v<Node, BinaryExpr>) {
                return node.lhs;
            } else if constexpr (std::is_same_v<Node, CastExpr>) {
                return node.operand;
            } else if constexpr (std::is_same_v<Node, CallExpr>) {
                return node.callee;
            } else if constexpr (std::is_same_v<Node, MethodCallExpr>) {
                return node.receiver;
            } else if constexpr (
                std::is_same_v<Node, FieldExpr> || std::is_same_v<Node, IndexExpr> ||
                std::is_same_v<Node, SliceExpr>
            ) {
                return node.base;
            } else {
                return ExprId{};
            }
        },
        data
    );
}

void Dumper::spine_open(const BinaryExpr& node) {
    open(binary_name(node.op));
}

void Dumper::spine_open(const CastExpr&) {
    open("as");
}

void Dumper::spine_open(const CallExpr&) {
    open("call");
}

void Dumper::spine_open(const MethodCallExpr&) {
    open("mcall");
}

void Dumper::spine_open(const FieldExpr&) {
    open(".");
}

void Dumper::spine_open(const IndexExpr&) {
    open("index");
}

void Dumper::spine_open(const SliceExpr&) {
    open("slice");
}

void Dumper::spine_close(const BinaryExpr& node) {
    child(node.rhs);
    close();
}

void Dumper::spine_close(const CastExpr& node) {
    space();
    type(node.type);
    close();
}

void Dumper::spine_close(const CallExpr& node) {
    expr_list(node.args);
    if (node.block.valid()) {
        child(node.block);
    }
    close();
}

void Dumper::spine_close(const MethodCallExpr& node) {
    space();
    name(node.name);
    type_args(node.generics);
    expr_list(node.args);
    if (node.block.valid()) {
        child(node.block);
    }
    close();
}

void Dumper::spine_close(const FieldExpr& node) {
    space();
    name(node.name);
    close();
}

void Dumper::spine_close(const IndexExpr& node) {
    child(node.index);
    close();
}

void Dumper::spine_close(const SliceExpr& node) {
    optional_child(node.lower);
    optional_child(node.upper);
    close();
}

void Dumper::emit(const StructLiteralExpr& node) {
    open("lit");
    child(node.path);

    for (const FieldInit& field : ast_.field_inits[node.fields]) {
        space();
        if (!field.value.valid()) {
            name(field.name);
            continue;
        }

        out_ += '(';
        name(field.name);
        child(field.value);
        out_ += ')';
    }

    close();
}

void Dumper::emit(const TryExpr& node) {
    open("try");
    child(node.operand);
    close();
}

void Dumper::emit(const RangeExpr& node) {
    open("range");
    optional_child(node.lower);
    optional_child(node.upper);
    close();
}

void Dumper::emit(const ArrayExpr& node) {
    if (node.repeat) {
        open("array-repeat");
        child(node.value);
        child(node.count);
        close();
        return;
    }
    open("array");
    expr_list(node.elements);
    close();
}

void Dumper::emit(const BlockExpr& node) {
    open(node.is_unsafe ? "unsafe" : "block");

    for (const StmtId id : ast_.stmt_lists[node.statements]) {
        space();
        stmt(id);
    }

    if (node.tail.valid()) {
        child(node.tail);
    }

    close();
}

void Dumper::emit(const ClosureExpr& node) {
    open(node.is_move ? "move-closure" : "closure");
    out_ += " (";

    bool first = true;
    for (const base::Symbol param : ast_.symbol_lists[node.params]) {
        if (!first) {
            space();
        }
        first = false;
        name(param);
    }

    out_ += ')';
    child(node.body);
    close();
}

void Dumper::emit(const IfExpr& node) {
    if (node.pattern.valid()) {
        open("iflet");
        space();
        pattern(node.pattern);
    } else {
        open("if");
    }

    child(node.condition);
    child(node.then_branch);
    if (node.else_branch.valid()) {
        child(node.else_branch);
    }
    close();
}

void Dumper::emit(const MatchExpr& node) {
    open("match");
    child(node.scrutinee);

    for (const MatchArm& arm : ast_.match_arms[node.arms]) {
        out_ += " (arm ";
        pattern(arm.pattern);
        if (arm.guard.valid()) {
            out_ += " when";
            child(arm.guard);
        }
        child(arm.body);
        close();
    }

    close();
}

void Dumper::emit(const LoopExpr& node) {
    open("loop");
    optional_label(node.label);
    child(node.body);
    close();
}

void Dumper::emit(const WhileExpr& node) {
    if (node.pattern.valid()) {
        open("whilelet");
        optional_label(node.label);
        space();
        pattern(node.pattern);
    } else {
        open("while");
        optional_label(node.label);
    }

    child(node.condition);
    child(node.body);
    close();
}

void Dumper::emit(const ForExpr& node) {
    open("for");
    optional_label(node.label);
    space();
    pattern(node.pattern);
    child(node.iterable);
    child(node.body);
    close();
}

void Dumper::emit(const ReturnExpr& node) {
    open("return");
    if (node.value.valid()) {
        child(node.value);
    }
    close();
}

void Dumper::emit(const BreakExpr& node) {
    open("break");
    optional_label(node.label);
    if (node.value.valid()) {
        child(node.value);
    }
    close();
}

void Dumper::emit(const ContinueExpr& node) {
    open("continue");
    optional_label(node.label);
    close();
}

void Dumper::emit(const ErrorExpr&) {
    out_ += "(error)";
}

void Dumper::emit(const LetStmt& node) {
    open(node.is_mut ? "var" : "let");
    space();
    pattern(node.pattern);
    optional_type(node.type);
    optional_child(node.init);
    attr_list(node.attrs);
    close();
}

void Dumper::emit(const DeferStmt& node) {
    open(node.on_error ? "errdefer" : "defer");
    child(node.body);
    close();
}

void Dumper::emit(const ExprStmt& node) {
    expr(node.expr);
}

void Dumper::emit(const ItemStmt& node) {
    item(node.item, 0);
}

}
