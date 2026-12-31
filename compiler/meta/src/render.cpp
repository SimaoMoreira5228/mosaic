#include "expand.hpp"

#include <format>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace mosaic::meta {

namespace {

std::string escaped_string(std::string_view text) {
    std::string out = "\"";
    for (const char character : text) {
        switch (character) {
        case '"':
        case '\\':
            out += '\\';
            out += character;
            break;
        case '\n':
            out += "\\n";
            break;
        case '\r':
            out += "\\r";
            break;
        case '\t':
            out += "\\t";
            break;
        default:
            out += character;
            break;
        }
    }
    out += '"';
    return out;
}

class SourceRenderer {
  public:
    SourceRenderer(const front::Ast& ast, const base::Interner& interner) :
        ast_(ast), interner_(interner) {
    }

    [[nodiscard]] std::string item(front::ItemId id) const {
        const front::Item& node = ast_.items[id];
        std::string out;
        for (const front::Attr& attr : ast_.attrs[node.attrs]) {
            out += render_attr(attr);
            out += '\n';
        }
        if (node.is_pub) {
            out += "pub ";
        }
        if (const auto* fn = std::get_if<front::FnItem>(&node.data)) {
            return out + function(*fn, node, 0, true);
        }
        if (const auto* extend = std::get_if<front::ExtendItem>(&node.data)) {
            out += "extend";
            out += generics(extend->generics);
            out += " ";
            out += type(extend->target);
            if (!ast_.type_lists[extend->conforms].empty()) {
                out += " : ";
                bool first = true;
                for (const front::TypeId conform : ast_.type_lists[extend->conforms]) {
                    if (!first) {
                        out += ", ";
                    }
                    first = false;
                    out += type(conform);
                }
            }
            out += " {\n";
            for (const front::ItemId method : ast_.item_lists[extend->methods]) {
                out += "    ";
                out += item(method);
                out += "\n";
            }
            out += "}\n";
            return out;
        }
        if (const auto* structure = std::get_if<front::StructItem>(&node.data)) {
            out += "struct ";
            out += name(structure->name);
            out += generics(structure->generics);
            out += " {\n";
            for (const front::Field& field : ast_.fields[structure->fields]) {
                out += "    ";
                if (field.is_pub) {
                    out += "pub ";
                }
                out += name(field.name);
                out += ": ";
                out += type(field.type);
                out += ";\n";
            }
            out += "}\n";
            return out;
        }
        return out;
    }

  private:
    [[nodiscard]] std::string name(base::Symbol symbol) const {
        return std::string(interner_.resolve(symbol));
    }

    [[nodiscard]] std::string render_attr(const front::Attr& attr) const {
        std::string out = "@";
        bool first = true;
        for (const base::Symbol segment : ast_.symbol_lists[attr.path]) {
            if (!first) {
                out += '.';
            }
            first = false;
            out += name(segment);
        }
        if (attr.has_args) {
            out += "(";
            bool first_arg = true;
            for (const front::ExprId arg : ast_.expr_lists[attr.args]) {
                if (!first_arg) {
                    out += ", ";
                }
                first_arg = false;
                out += expr(arg, 0);
            }
            out += ")";
        }
        return out;
    }

    [[nodiscard]] std::string generics(front::List<front::GenericParam> list) const {
        if (ast_.generic_params[list].empty()) {
            return {};
        }
        std::string out = "<";
        bool first = true;
        for (const front::GenericParam& param : ast_.generic_params[list]) {
            if (!first) {
                out += ", ";
            }
            first = false;
            if (param.is_const) {
                out += "const ";
            }
            out += name(param.name);
            if (param.is_const) {
                out += ": ";
                out += type(param.type);
            } else if (!ast_.type_lists[param.bounds].empty()) {
                out += ": ";
                bool first_bound = true;
                for (const front::TypeId bound : ast_.type_lists[param.bounds]) {
                    if (!first_bound) {
                        out += " + ";
                    }
                    first_bound = false;
                    out += type(bound);
                }
            }
        }
        out += ">";
        return out;
    }

    [[nodiscard]] std::string type_args(front::List<front::TypeId> list) const {
        if (ast_.type_lists[list].empty()) {
            return {};
        }
        std::string out = "<";
        bool first = true;
        for (const front::TypeId arg : ast_.type_lists[list]) {
            if (!first) {
                out += ", ";
            }
            first = false;
            out += type(arg);
        }
        out += ">";
        return out;
    }

    [[nodiscard]] std::string type(front::TypeId id) const {
        if (!id.valid()) {
            return {};
        }
        return std::visit(
            [&](const auto& node) -> std::string {
                using Node = std::decay_t<decltype(node)>;
                if constexpr (std::is_same_v<Node, front::PathType>) {
                    std::string out;
                    bool first = true;
                    for (const base::Symbol segment : ast_.symbol_lists[node.segments]) {
                        if (!first) {
                            out += '.';
                        }
                        first = false;
                        out += name(segment);
                    }
                    out += type_args(node.generics);
                    return out;
                } else if constexpr (std::is_same_v<Node, front::RefType>) {
                    return std::string(node.is_mut ? "&mut " : "&") + type(node.inner);
                } else if constexpr (std::is_same_v<Node, front::RawType>) {
                    return "raw<" + type(node.inner) + ">";
                } else if constexpr (std::is_same_v<Node, front::ArrayType>) {
                    return type(node.element) + "[" + expr(node.length, 0) + "]";
                } else if constexpr (std::is_same_v<Node, front::ConstType>) {
                    return expr(node.value, 0);
                } else {
                    return "()";
                }
            },
            ast_.types[id].data
        );
    }

    [[nodiscard]] std::string pattern(front::PatternId id) const {
        if (!id.valid()) {
            return "_";
        }
        return std::visit(
            [&](const auto& node) -> std::string {
                using Node = std::decay_t<decltype(node)>;
                if constexpr (std::is_same_v<Node, front::WildcardPattern>) {
                    return "_";
                } else if constexpr (std::is_same_v<Node, front::BindingPattern>) {
                    return std::string(node.is_mut ? "mut " : "") + name(node.name);
                } else if constexpr (std::is_same_v<Node, front::PathPattern>) {
                    std::string out;
                    bool first = true;
                    for (const base::Symbol segment : ast_.symbol_lists[node.segments]) {
                        if (!first) {
                            out += '.';
                        }
                        first = false;
                        out += name(segment);
                    }
                    return out;
                } else if constexpr (std::is_same_v<Node, front::VariantPattern>) {
                    std::string out;
                    bool first = true;
                    for (const base::Symbol segment : ast_.symbol_lists[node.segments]) {
                        if (!first) {
                            out += '.';
                        }
                        first = false;
                        out += name(segment);
                    }
                    out += "(";
                    bool first_element = true;
                    for (const front::PatternId element : ast_.pattern_lists[node.elements]) {
                        if (!first_element) {
                            out += ", ";
                        }
                        first_element = false;
                        out += pattern(element);
                    }
                    out += ")";
                    return out;
                } else if constexpr (std::is_same_v<Node, front::StructPattern>) {
                    std::string out;
                    bool first = true;
                    for (const base::Symbol segment : ast_.symbol_lists[node.segments]) {
                        if (!first) {
                            out += '.';
                        }
                        first = false;
                        out += name(segment);
                    }
                    out += " { ";
                    bool first_field = true;
                    for (const front::FieldPattern& field : ast_.field_patterns[node.fields]) {
                        if (!first_field) {
                            out += ", ";
                        }
                        first_field = false;
                        out += name(field.name);
                        if (field.pattern.valid()) {
                            out += ": ";
                            out += pattern(field.pattern);
                        }
                    }
                    out += " }";
                    return out;
                } else {
                    return "_";
                }
            },
            ast_.patterns[id].data
        );
    }

    [[nodiscard]] std::string
    function(const front::FnItem& fn, const front::Item& item, int indent, bool already_pub) const {
        std::string out;
        if (item.is_pub && !already_pub) {
            out += "pub ";
        }
        if (fn.is_static) {
            out += "static ";
        }
        if (fn.is_unsafe) {
            out += "unsafe ";
        }
        out += "fn ";
        out += name(fn.name);
        out += generics(fn.generics);
        out += "(";
        bool first = true;
        if (fn.receiver == front::Receiver::Value) {
            out += "self";
            first = false;
        } else if (fn.receiver == front::Receiver::Ref) {
            out += "&self";
            first = false;
        } else if (fn.receiver == front::Receiver::RefMut) {
            out += "&mut self";
            first = false;
        }
        for (const front::Param& param : ast_.params[fn.params]) {
            if (!first) {
                out += ", ";
            }
            first = false;
            out += name(param.name);
            out += ": ";
            out += type(param.type);
            if (param.default_value.valid()) {
                out += " = ";
                out += expr(param.default_value, indent);
            }
        }
        out += ")";
        if (fn.ret.valid()) {
            out += " -> ";
            out += type(fn.ret);
        }
        if (fn.body.valid()) {
            out += " ";
            out += expr(fn.body, indent);
        } else {
            out += ";";
        }
        return out;
    }

    [[nodiscard]] std::string statement(front::StmtId id, int indent) const {
        const std::string pad(static_cast<std::size_t>(indent) * 4, ' ');
        return std::visit(
            [&](const auto& node) -> std::string {
                using Node = std::decay_t<decltype(node)>;
                if constexpr (std::is_same_v<Node, front::LetStmt>) {
                    std::string out = pad + "let ";
                    if (node.is_mut) {
                        out += "mut ";
                    }
                    out += pattern(node.pattern);
                    if (node.type.valid()) {
                        out += ": " + type(node.type);
                    }
                    if (node.init.valid()) {
                        out += " = " + expr(node.init, indent);
                    }
                    out += ";\n";
                    return out;
                } else if constexpr (std::is_same_v<Node, front::ExprStmt>) {
                    return pad + expr(node.expr, indent) + ";\n";
                } else if constexpr (std::is_same_v<Node, front::DeferStmt>) {
                    return pad + std::string(node.on_error ? "errdefer " : "defer ") +
                        expr(node.body, indent) + ";\n";
                } else {
                    return pad + ";\n";
                }
            },
            ast_.stmts[id].data
        );
    }

    [[nodiscard]] std::string block(const front::BlockExpr& node, int indent) const {
        const std::string pad(static_cast<std::size_t>(indent) * 4, ' ');
        if (ast_.stmt_lists[node.statements].empty() && !node.tail.valid()) {
            return "{}";
        }
        std::string out = "{\n";
        for (const front::StmtId statement_id : ast_.stmt_lists[node.statements]) {
            out += statement(statement_id, indent + 1);
        }
        if (node.tail.valid()) {
            out += std::string(static_cast<std::size_t>(indent + 1) * 4, ' ');
            out += expr(node.tail, indent + 1);
            out += "\n";
        }
        out += pad;
        out += "}";
        return out;
    }

    [[nodiscard]] std::string expr(front::ExprId id, int indent) const {
        if (!id.valid()) {
            return {};
        }
        return std::visit(
            [&](const auto& node) -> std::string {
                using Node = std::decay_t<decltype(node)>;
                if constexpr (std::is_same_v<Node, front::LiteralExpr>) {
                    const front::Literal& literal = node.literal;
                    switch (literal.kind) {
                    case front::LiteralKind::String:
                        return escaped_string(ast_.strings[literal.bytes()]);
                    case front::LiteralKind::True:
                        return "true";
                    case front::LiteralKind::False:
                        return "false";
                    case front::LiteralKind::Null:
                        return "null";
                    default:
                        return name(literal.text);
                    }
                } else if constexpr (std::is_same_v<Node, front::NameExpr>) {
                    return name(node.name) + type_args(node.generics);
                } else if constexpr (std::is_same_v<Node, front::SelfExpr>) {
                    return "self";
                } else if constexpr (std::is_same_v<Node, front::UnaryExpr>) {
                    const std::string operand = expr(node.operand, indent);
                    switch (node.op) {
                    case front::UnaryOp::Negate:
                        return "-" + operand;
                    case front::UnaryOp::Not:
                        return "!" + operand;
                    case front::UnaryOp::BitNot:
                        return "~" + operand;
                    case front::UnaryOp::Deref:
                        return "*" + operand;
                    case front::UnaryOp::AddrOf:
                        return "&" + operand;
                    case front::UnaryOp::AddrOfMut:
                        return "&mut " + operand;
                    case front::UnaryOp::AddrOfRawMut:
                        return "&raw mut " + operand;
                    }
                    return operand;
                } else if constexpr (std::is_same_v<Node, front::BinaryExpr>) {
                    const auto op = [&] {
                        switch (node.op) {
                        case front::BinaryOp::Add:
                            return "+";
                        case front::BinaryOp::Sub:
                            return "-";
                        case front::BinaryOp::Mul:
                            return "*";
                        case front::BinaryOp::Div:
                            return "/";
                        case front::BinaryOp::Rem:
                            return "%";
                        case front::BinaryOp::BitAnd:
                            return "&";
                        case front::BinaryOp::BitOr:
                            return "|";
                        case front::BinaryOp::BitXor:
                            return "^";
                        case front::BinaryOp::Shl:
                            return "<<";
                        case front::BinaryOp::Shr:
                            return ">>";
                        case front::BinaryOp::And:
                            return "&&";
                        case front::BinaryOp::Or:
                            return "||";
                        case front::BinaryOp::Eq:
                            return "==";
                        case front::BinaryOp::Ne:
                            return "!=";
                        case front::BinaryOp::Lt:
                            return "<";
                        case front::BinaryOp::Gt:
                            return ">";
                        case front::BinaryOp::Le:
                            return "<=";
                        case front::BinaryOp::Ge:
                            return ">=";
                        case front::BinaryOp::Assign:
                            return "=";
                        default:
                            return "+=";
                        }
                    }();
                    return "(" + expr(node.lhs, indent) + " " + op + " " + expr(node.rhs, indent) +
                        ")";
                } else if constexpr (std::is_same_v<Node, front::FieldExpr>) {
                    return expr(node.base, indent) + "." + name(node.name);
                } else if constexpr (std::is_same_v<Node, front::MethodCallExpr>) {
                    std::string out = expr(node.receiver, indent) + "." + name(node.name) +
                        type_args(node.generics) + "(";
                    bool first = true;
                    for (const front::ExprId arg : ast_.expr_lists[node.args]) {
                        if (!first) {
                            out += ", ";
                        }
                        first = false;
                        out += expr(arg, indent);
                    }
                    out += ")";
                    return out;
                } else if constexpr (std::is_same_v<Node, front::CallExpr>) {
                    std::string out = expr(node.callee, indent) + "(";
                    bool first = true;
                    for (const front::ExprId arg : ast_.expr_lists[node.args]) {
                        if (!first) {
                            out += ", ";
                        }
                        first = false;
                        out += expr(arg, indent);
                    }
                    out += ")";
                    return out;
                } else if constexpr (std::is_same_v<Node, front::StructLiteralExpr>) {
                    std::string out = expr(node.path, indent) + " {";
                    bool first = true;
                    for (const front::FieldInit& field : ast_.field_inits[node.fields]) {
                        out += first ? " " : ", ";
                        first = false;
                        out += name(field.name);
                        if (field.value.valid()) {
                            out += ": " + expr(field.value, indent);
                        }
                    }
                    if (!first) {
                        out += " ";
                    }
                    out += "}";
                    return out;
                } else if constexpr (std::is_same_v<Node, front::ReturnExpr>) {
                    if (!node.value.valid()) {
                        return "return";
                    }
                    return "return " + expr(node.value, indent);
                } else if constexpr (std::is_same_v<Node, front::BlockExpr>) {
                    return block(node, indent);
                } else if constexpr (std::is_same_v<Node, front::IfExpr>) {
                    std::string out = "if ";
                    if (node.pattern.valid()) {
                        out += "let " + pattern(node.pattern) + " = ";
                    }
                    out += expr(node.condition, indent);
                    out += " ";
                    out += expr(node.then_branch, indent);
                    if (node.else_branch.valid()) {
                        out += " else ";
                        out += expr(node.else_branch, indent);
                    }
                    return out;
                } else if constexpr (std::is_same_v<Node, front::MatchExpr>) {
                    const std::string pad(static_cast<std::size_t>(indent) * 4, ' ');
                    std::string out = "match " + expr(node.scrutinee, indent) + " {\n";
                    for (const front::MatchArm& arm : ast_.match_arms[node.arms]) {
                        out += std::string(static_cast<std::size_t>(indent + 1) * 4, ' ');
                        out += pattern(arm.pattern);
                        out += " => ";
                        out += expr(arm.body, indent + 1);
                        out += ",\n";
                    }
                    out += pad;
                    out += "}";
                    return out;
                } else if constexpr (std::is_same_v<Node, front::ArrayExpr>) {
                    if (node.repeat) {
                        return "[" + expr(node.value, indent) + "; " + expr(node.count, indent) +
                            "]";
                    }
                    std::string out = "[";
                    bool first = true;
                    for (const front::ExprId element : ast_.expr_lists[node.elements]) {
                        if (!first) {
                            out += ", ";
                        }
                        first = false;
                        out += expr(element, indent);
                    }
                    out += "]";
                    return out;
                } else {
                    return "<expr>";
                }
            },
            ast_.exprs[id].data
        );
    }

    const front::Ast& ast_;
    const base::Interner& interner_;
};

}

std::string Expander::render_item(std::uint32_t unit, front::ItemId item) const {
    SourceRenderer renderer(asts_[unit], interner_);
    return renderer.item(item);
}

} // namespace mosaic::meta
