#include <format>
#include <string_view>
#include <variant>

#include "check/body/checker.hpp"
#include "types/core/errors.hpp"

namespace mosaic::sema {

namespace {

enum class OpGroup : std::uint8_t {
    Arithmetic,
    Bitwise,
    Shift,
    Equality,
    Ordering,
    Logical,
    Assign,
    CompoundAssign,
};

OpGroup group_of(front::BinaryOp op) {
    using front::BinaryOp;

    switch (op) {
    case BinaryOp::Add:
    case BinaryOp::Sub:
    case BinaryOp::Mul:
    case BinaryOp::Div:
    case BinaryOp::Rem:
        return OpGroup::Arithmetic;
    case BinaryOp::BitAnd:
    case BinaryOp::BitOr:
    case BinaryOp::BitXor:
        return OpGroup::Bitwise;
    case BinaryOp::Shl:
    case BinaryOp::Shr:
        return OpGroup::Shift;
    case BinaryOp::Eq:
    case BinaryOp::Ne:
        return OpGroup::Equality;
    case BinaryOp::Lt:
    case BinaryOp::Gt:
    case BinaryOp::Le:
    case BinaryOp::Ge:
        return OpGroup::Ordering;
    case BinaryOp::And:
    case BinaryOp::Or:
        return OpGroup::Logical;
    case BinaryOp::Assign:
        return OpGroup::Assign;
    default:
        return OpGroup::CompoundAssign;
    }
}

front::BinaryOp underlying(front::BinaryOp op) {
    using front::BinaryOp;

    switch (op) {
    case BinaryOp::AddAssign:
        return BinaryOp::Add;
    case BinaryOp::SubAssign:
        return BinaryOp::Sub;
    case BinaryOp::MulAssign:
        return BinaryOp::Mul;
    case BinaryOp::DivAssign:
        return BinaryOp::Div;
    case BinaryOp::RemAssign:
        return BinaryOp::Rem;
    case BinaryOp::BitAndAssign:
        return BinaryOp::BitAnd;
    case BinaryOp::BitOrAssign:
        return BinaryOp::BitOr;
    case BinaryOp::BitXorAssign:
        return BinaryOp::BitXor;
    case BinaryOp::ShlAssign:
        return BinaryOp::Shl;
    case BinaryOp::ShrAssign:
        return BinaryOp::Shr;
    default:
        return op;
    }
}

std::string_view method_text(front::BinaryOp op) {
    using front::BinaryOp;

    switch (underlying(op)) {
    case BinaryOp::Add:
        return "add";
    case BinaryOp::Sub:
        return "sub";
    case BinaryOp::Mul:
        return "mul";
    case BinaryOp::Div:
        return "div";
    case BinaryOp::Rem:
        return "rem";
    case BinaryOp::Lt:
    case BinaryOp::Gt:
        return "lt";
    case BinaryOp::Le:
    case BinaryOp::Ge:
        return "le";
    default:
        return {};
    }
}

std::string_view interface_text(front::BinaryOp op) {
    using front::BinaryOp;

    switch (underlying(op)) {
    case BinaryOp::Add:
        return "Add";
    case BinaryOp::Sub:
        return "Sub";
    case BinaryOp::Mul:
        return "Mul";
    case BinaryOp::Div:
        return "Div";
    case BinaryOp::Rem:
        return "Rem";
    case BinaryOp::Lt:
    case BinaryOp::Le:
    case BinaryOp::Gt:
    case BinaryOp::Ge:
        return "Ordered";
    default:
        return {};
    }
}

std::string_view op_text(front::BinaryOp op) {
    using front::BinaryOp;

    switch (underlying(op)) {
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
    case BinaryOp::And:
        return "&&";
    case BinaryOp::Or:
        return "||";
    default:
        return "=";
    }
}

bool is_unit_enum(const Typed& typed, DefId def) {
    const AdtInfo* info = typed.adts.find(def);
    if (info == nullptr || !info->is_enum) {
        return false;
    }

    for (const VariantInfo& variant : typed.adts.variants_of(*info)) {
        if (variant.kind != front::VariantKind::Unit) {
            return false;
        }
    }
    return true;
}

}

bool BodyChecker::overloadable_operator(front::BinaryOp op) {
    return !method_text(op).empty();
}

DefId BodyChecker::operator_interface(front::BinaryOp op) const {
    const std::string_view name = interface_text(op);
    if (name.empty()) {
        return DefId{};
    }

    const auto symbol = ctx_.interner.find(name);
    return symbol ? package_.builtins.find(*symbol) : DefId{};
}

DefId BodyChecker::operator_method(front::BinaryOp op, TypeRef type, base::Span span, bool report) {
    const std::string_view name = method_text(op);
    if (name.empty()) {
        return DefId{};
    }

    const TypeRef resolved = types_.underlying(infer_.resolve(type));
    const TypeNode node = types_.node(resolved);
    if (node.kind == TypeKind::Error || node.kind == TypeKind::Never) {
        return DefId{};
    }

    const DefId interface = operator_interface(op);
    if (!interface.valid()) {
        return DefId{};
    }

    const auto method = ctx_.interner.find(name);
    if (!method) {
        return DefId{};
    }

    const std::string_view interface_name = interface_text(op);

    if (node.kind == TypeKind::Adt) {
        const DefId adt{node.a};
        if (package_.defs[adt].kind == DefKind::Builtin) {
            return DefId{};
        }
        if (!ctx_.typed.sigs.conforms(adt, interface)) {
            return DefId{};
        }

        const DefId found = package_.members.find(adt, *method);
        if (!found.valid() && report) {
            const std::string_view owner = ctx_.interner.resolve(package_.defs[adt].name);
            error(
                type_error::unknown_method,
                span,
                std::format(
                    "`{}` conforms to `{}`, but has no method `{}`",
                    owner,
                    interface_name,
                    name
                )
            );
        }
        return found;
    }

    return DefId{};
}

bool BodyChecker::supports_operator(front::BinaryOp op, TypeRef type) {
    const TypeRef resolved = types_.underlying(infer_.resolve(type));
    const TypeNode node = types_.node(resolved);
    const OpGroup group = group_of(op);

    if (node.kind == TypeKind::Error || node.kind == TypeKind::SelfParam) {
        return true;
    }

    if (node.kind == TypeKind::Infer) {
        const bool is_float_var = infer_.kind_of(node.a) == VarKind::Float;
        const bool integral = group == OpGroup::Bitwise || group == OpGroup::Shift;
        return !(is_float_var && integral);
    }

    if (node.kind == TypeKind::Param) {
        if (overloadable_operator(op)) {
            const DefId interface = operator_interface(op);
            return interface.valid() && param_has_bound(node, interface, 0);
        }

        if (group == OpGroup::Equality) {
            return has_class(resolved, InterfaceClass::Eq);
        }
        return false;
    }

    if (node.kind == TypeKind::Adt) {
        const DefId def{node.a};
        const bool builtin = package_.defs[def].kind == DefKind::Builtin;

        if (overloadable_operator(op) && !builtin) {
            return operator_method(op, resolved, {}, false).valid();
        }

        switch (group) {
        case OpGroup::Equality:
            return builtin || adt_has_class(def, InterfaceClass::Eq);
        default:
            return false;
        }
    }

    switch (group) {
    case OpGroup::Arithmetic:
        return is_numeric(node.kind);
    case OpGroup::Bitwise:
        return is_integer(node.kind) || node.kind == TypeKind::Bool;
    case OpGroup::Shift:
        return is_integer(node.kind);
    case OpGroup::Equality:
        return is_primitive(node.kind) ? node.kind != TypeKind::Void && node.kind != TypeKind::Never
                                       : node.kind == TypeKind::Raw || is_reference(node.kind);
    case OpGroup::Ordering:
        return is_numeric(node.kind) || node.kind == TypeKind::Char ||
            node.kind == TypeKind::StringView || node.kind == TypeKind::String ||
            node.kind == TypeKind::ByteView;
    default:
        return false;
    }
}

TypeRef BodyChecker::check_binary(front::ExprId id, const front::BinaryExpr& expr) {
    const OpGroup group = group_of(expr.op);

    if (group == OpGroup::Assign || group == OpGroup::CompoundAssign) {
        return check_assign(id, expr);
    }

    const base::Span span = span_of(id);
    const TypeRef lhs = check_expr(expr.lhs);
    const TypeRef rhs = check_expr(expr.rhs);

    if (group == OpGroup::Logical) {
        static_cast<void>(coerce(lhs, primitive(TypeKind::Bool), span_of(expr.lhs)));
        static_cast<void>(coerce(rhs, primitive(TypeKind::Bool), span_of(expr.rhs)));
        return primitive(TypeKind::Bool);
    }

    const TypeKind left = kind(lhs);
    const TypeKind right = kind(rhs);
    const bool silent = left == TypeKind::Never || left == TypeKind::Error ||
        right == TypeKind::Never || right == TypeKind::Error;
    const bool comparison = group == OpGroup::Equality || group == OpGroup::Ordering;
    const TypeRef result = comparison ? primitive(TypeKind::Bool) : lhs;

    if (silent) {
        return result;
    }

    if (group == OpGroup::Shift) {
        if (!supports_operator(expr.op, lhs) || !supports_operator(expr.op, rhs)) {
            error(
                type_error::binary_op,
                span,
                std::format(
                    "cannot apply `{}` to `{}` and `{}`",
                    op_text(expr.op),
                    show(lhs),
                    show(rhs)
                )
            );
        }
        return result;
    }

    if (!infer_.unify(lhs, rhs)) {
        error(
            type_error::binary_op,
            span,
            std::format(
                "mismatched operand types `{}` and `{}` for `{}`; there are no implicit "
                "conversions, use `as`",
                show(lhs),
                show(rhs),
                op_text(expr.op)
            )
        );
        return result;
    }

    const TypeNode operand = types_.node(types_.underlying(infer_.resolve(lhs)));
    const bool overloaded = overloadable_operator(expr.op) && operand.kind == TypeKind::Adt &&
        package_.defs[DefId{operand.a}].kind != DefKind::Builtin;

    if (overloaded) {
        const DefId method = operator_method(expr.op, lhs, span, true);
        if (method.valid()) {
            out_.methods[id.value] = method;
        } else {
            error(
                type_error::binary_op,
                span,
                std::format(
                    "cannot apply `{}` to type `{}`; it must conform to `{}` and define `{}`",
                    op_text(expr.op),
                    show(lhs),
                    interface_text(expr.op),
                    method_text(expr.op)
                )
            );
        }
        return result;
    }

    if (!supports_operator(expr.op, lhs)) {
        error(
            type_error::binary_op,
            span,
            std::format("cannot apply `{}` to type `{}`", op_text(expr.op), show(lhs))
        );
        return result;
    }

    if (group == OpGroup::Equality && operand.kind == TypeKind::Adt &&
        package_.defs[DefId{operand.a}].kind != DefKind::Builtin &&
        adt_has_class(DefId{operand.a}, InterfaceClass::Eq)) {
        if (const auto same = ctx_.interner.find("same")) {
            const DefId method = package_.members.find(DefId{operand.a}, *same);
            if (method.valid() && package_.defs[method].kind == DefKind::Method) {
                out_.methods[id.value] = method;
            }
        }
    }

    return result;
}

TypeRef BodyChecker::check_assign(front::ExprId id, const front::BinaryExpr& expr) {
    const TypeRef lhs = check_expr(expr.lhs);
    const TypeRef rhs = check_expr(expr.rhs);
    const base::Span span = span_of(expr.lhs);

    note_mutation(expr.lhs);

    const PlaceInfo place = place_of(expr.lhs);
    if (place.kind == PlaceKind::NotPlace) {
        error(type_error::assign_target, span, "invalid left-hand side of an assignment");
    } else {
        report_place(place, span, "assign to");
    }

    if (expr.op == front::BinaryOp::Assign) {
        static_cast<void>(coerce(rhs, lhs, span_of(expr.rhs)));
        return primitive(TypeKind::Void);
    }

    const front::BinaryOp op = underlying(expr.op);
    const TypeKind left = kind(lhs);
    const TypeKind right = kind(rhs);
    if (left == TypeKind::Error || right == TypeKind::Error || right == TypeKind::Never) {
        return primitive(TypeKind::Void);
    }

    const bool shift = group_of(op) == OpGroup::Shift;
    const bool compatible = shift ? supports_operator(op, rhs) : infer_.unify(lhs, rhs);
    const TypeNode operand = types_.node(types_.underlying(infer_.resolve(lhs)));
    const bool overloaded = overloadable_operator(op) && operand.kind == TypeKind::Adt &&
        package_.defs[DefId{operand.a}].kind != DefKind::Builtin;

    if (overloaded) {
        const DefId method = compatible ? operator_method(op, lhs, span, true) : DefId{};
        if (method.valid()) {
            out_.methods[id.value] = method;
        } else {
            error(
                type_error::binary_op,
                span_of(expr.rhs),
                std::format(
                    "cannot apply `{}=` to `{}` and `{}`",
                    op_text(op),
                    show(lhs),
                    show(rhs)
                )
            );
        }
        return primitive(TypeKind::Void);
    }

    if (!compatible || !supports_operator(op, lhs)) {
        error(
            type_error::binary_op,
            span_of(expr.rhs),
            std::format("cannot apply `{}=` to `{}` and `{}`", op_text(op), show(lhs), show(rhs))
        );
    }

    return primitive(TypeKind::Void);
}

TypeRef BodyChecker::check_unary(front::ExprId id, const front::UnaryExpr& expr) {
    const base::Span span = span_of(id);

    if (expr.op == front::UnaryOp::Negate) {
        const front::ExprData& data = ast().exprs[expr.operand].data;
        const auto* literal = std::get_if<front::LiteralExpr>(&data);

        if (literal != nullptr && literal->literal.kind == front::LiteralKind::Integer) {
            const TypeRef type = literal_type(literal->literal, true, span_of(expr.operand));
            record(expr.operand, type);
            return type;
        }
    }

    const TypeRef operand = check_expr(expr.operand);
    const TypeRef resolved = infer_.resolve(operand);
    const TypeNode node = types_.node(resolved);
    const TypeNode value = types_.node(types_.underlying(resolved));
    const bool unknown = node.kind == TypeKind::Error || node.kind == TypeKind::Never;

    switch (expr.op) {
    case front::UnaryOp::Negate: {
        const bool var = node.kind == TypeKind::Infer;
        const bool ok = unknown || var || is_float(value.kind) ||
            (is_integer(value.kind) && is_signed(value.kind)) ||
            (value.kind == TypeKind::Param && has_class(resolved, InterfaceClass::Arithmetic));
        if (!ok) {
            error(
                type_error::unary_op,
                span,
                std::format("cannot negate a value of type `{}`", show(resolved))
            );
        }
        return operand;
    }
    case front::UnaryOp::Not:
        if (!unknown && value.kind != TypeKind::Bool && node.kind != TypeKind::Infer) {
            error(
                type_error::unary_op,
                span,
                std::format("`!` requires `bool`, found `{}`", show(resolved))
            );
        }
        return primitive(TypeKind::Bool);
    case front::UnaryOp::BitNot:
        if (!unknown && !is_integer(value.kind) && node.kind != TypeKind::Infer) {
            error(
                type_error::unary_op,
                span,
                std::format("`~` requires an integer, found `{}`", show(resolved))
            );
        }
        return operand;
    case front::UnaryOp::Deref:
        if (is_reference(node.kind)) {
            return TypeRef{node.a};
        }
        if (node.kind == TypeKind::Raw) {
            require_unsafe(span, "dereferencing a raw pointer");
            return TypeRef{node.a};
        }
        if (!unknown && node.kind != TypeKind::Infer) {
            error(
                type_error::unary_op,
                span,
                std::format("cannot dereference a value of type `{}`", show(resolved))
            );
        }
        return primitive(TypeKind::Error);
    case front::UnaryOp::AddrOf:
        return types_.ref(operand, false);
    case front::UnaryOp::AddrOfMut:
        require_mutable_place(expr.operand, span, "borrow");
        note_mutation(expr.operand);
        return types_.ref(operand, true);
    case front::UnaryOp::AddrOfRawMut:
        return types_.raw(operand);
    }

    return primitive(TypeKind::Error);
}

TypeRef BodyChecker::check_cast(const front::CastExpr& expr) {
    const TypeRef from = check_expr(expr.operand);
    const TypeRef to = expr.type.valid() ? out_.ast_types[expr.type.value] : TypeRef{};
    if (!to.valid()) {
        return primitive(TypeKind::Error);
    }

    if (!castable(from, to)) {
        error(
            type_error::cast,
            span_of(expr.operand),
            std::format("cannot cast `{}` to `{}`", show(from), show(to))
        );
        return to;
    }

    const TypeNode source = types_.node(infer_.resolve(from));
    const bool integral = is_integer(source.kind) ||
        (source.kind == TypeKind::Infer && infer_.kind_of(source.a) == VarKind::Int);
    if (kind(to) == TypeKind::Raw && integral) {
        require_unsafe(span_of(expr.operand), "converting an integer to a pointer");
    }
    if (source.kind == TypeKind::ByteView && kind(to) == TypeKind::StringView) {
        require_unsafe(
            span_of(expr.operand),
            "reinterpreting bytes as UTF-8 text without validation",
            false
        );
    }

    return to;
}

bool BodyChecker::castable(TypeRef from, TypeRef to) {
    const TypeRef source = types_.underlying(infer_.resolve(from));
    const TypeRef target = types_.underlying(infer_.resolve(to));
    if (source == target) {
        return true;
    }

    const TypeNode left = types_.node(source);
    const TypeNode right = types_.node(target);

    const bool unknown = left.kind == TypeKind::Error || right.kind == TypeKind::Error ||
        left.kind == TypeKind::Never;
    if (unknown) {
        return true;
    }

    if (left.kind == TypeKind::Infer) {
        const VarKind var = infer_.kind_of(left.a);
        if (var == VarKind::General) {
            return true;
        }
        return is_numeric(right.kind) || (var == VarKind::Int && right.kind == TypeKind::Char) ||
            (var == VarKind::Int && right.kind == TypeKind::Raw);
    }

    if (is_numeric(left.kind) && is_numeric(right.kind)) {
        return true;
    }
    if (left.kind == TypeKind::Bool && is_integer(right.kind)) {
        return true;
    }
    if (left.kind == TypeKind::Char && is_integer(right.kind)) {
        return true;
    }
    if (right.kind == TypeKind::Char && is_integer(left.kind)) {
        return integer_bits(left.kind) <= 32 && !is_signed(left.kind);
    }
    if (left.kind == TypeKind::Adt && is_integer(right.kind)) {
        return is_unit_enum(ctx_.typed, DefId{left.a});
    }
    if (left.kind == TypeKind::Raw) {
        return right.kind == TypeKind::Raw || right.kind == TypeKind::Usize ||
            right.kind == TypeKind::Isize;
    }
    if (right.kind == TypeKind::Raw) {
        return is_reference(left.kind) || left.kind == TypeKind::Usize ||
            left.kind == TypeKind::Isize;
    }
    if ((left.kind == TypeKind::StringView && right.kind == TypeKind::ByteView) ||
        (left.kind == TypeKind::ByteView && right.kind == TypeKind::StringView)) {
        return true;
    }

    return false;
}

PlaceInfo BodyChecker::place_of(front::ExprId id) {
    const front::ExprData& data = ast().exprs[id].data;

    if (std::holds_alternative<front::NameExpr>(data) ||
        std::holds_alternative<front::SelfExpr>(data)) {
        const Resolution& resolution = res_.of(id);

        if (resolution.kind == ResKind::Local) {
            const LocalDef& local = res_.locals[range_.start + resolution.id];
            return PlaceInfo{
                .kind = local.is_mut ? PlaceKind::Mutable : PlaceKind::Immutable,
                .name = local.name,
            };
        }

        if (resolution.kind == ResKind::Field) {
            const PlaceKind kind = receiver_ == front::Receiver::RefMut ? PlaceKind::Mutable
                : receiver_ == front::Receiver::Ref                     ? PlaceKind::Shared
                                                                        : PlaceKind::Immutable;
            return PlaceInfo{.kind = kind, .name = package_.names.self_value};
        }

        const bool resolved = resolution.resolved();
        return PlaceInfo::of(resolved ? PlaceKind::NotPlace : PlaceKind::Mutable);
    }

    front::ExprId base;
    if (const auto* field = std::get_if<front::FieldExpr>(&data)) {
        if (res_.of(id).resolved()) {
            return PlaceInfo::of(PlaceKind::NotPlace);
        }
        base = field->base;
    } else if (const auto* index = std::get_if<front::IndexExpr>(&data)) {
        base = index->base;
    } else if (const auto* unary = std::get_if<front::UnaryExpr>(&data)) {
        if (unary->op != front::UnaryOp::Deref) {
            return PlaceInfo::of(PlaceKind::NotPlace);
        }
        base = unary->operand;
    } else {
        return PlaceInfo::of(PlaceKind::NotPlace);
    }

    if (!base.valid()) {
        return PlaceInfo{};
    }

    const TypeKind base_kind = types_.kind(infer_.resolve(out_.exprs[base.value]));
    if (base_kind == TypeKind::RefMut || base_kind == TypeKind::SliceMut ||
        base_kind == TypeKind::Raw) {
        return PlaceInfo::of(PlaceKind::Mutable);
    }
    const bool text = base_kind == TypeKind::String || base_kind == TypeKind::StringView ||
        base_kind == TypeKind::ByteView;
    if (base_kind == TypeKind::Ref || base_kind == TypeKind::Slice || text) {
        return PlaceInfo::of(PlaceKind::Shared);
    }

    const bool through_value = std::holds_alternative<front::UnaryExpr>(data);
    return through_value ? PlaceInfo{} : place_of(base);
}

void BodyChecker::report_place(const PlaceInfo& place, base::Span span, std::string_view action) {
    if (place.kind == PlaceKind::Immutable) {
        error(
            type_error::mutability,
            span,
            std::format(
                "cannot {} `{}` because it is not declared with `var`",
                action,
                text(place.name)
            )
        );
    } else if (place.kind == PlaceKind::Shared) {
        error(
            type_error::mutability,
            span,
            std::format("cannot {} data behind a `&` reference", action)
        );
    }
}

void BodyChecker::require_mutable_place(
    front::ExprId id,
    base::Span span,
    std::string_view action
) {
    report_place(place_of(id), span, action);
}

}
