#include <bit>
#include <variant>

#include "lower/lowerer.hpp"

namespace mosaic::mir {

namespace {

bool is_unsized_target(sema::TypeKind kind) {
    return kind == sema::TypeKind::Slice;
}

}

LocalId FunctionLowerer::new_temp(sema::TypeRef type) {
    const LocalId temp = builder_.new_temp(type);
    if (!live() || !copy_.needs_release(type)) {
        return temp;
    }

    if (!copy_.is_linear(type)) {
        builder_.emit({}, DropIfAvailable{.place = builder_.place(temp), .point = {}});
    }
    register_drop(temp, statement_span_);
    return temp;
}

Operand FunctionLowerer::operand_of(const Place& place, sema::TypeRef type) {
    const OperandKind kind = copy_.is_copy(type) ? OperandKind::Copy : OperandKind::Move;
    return Operand{.kind = kind, .place = place, .constant = {}};
}

Operand FunctionLowerer::move_of(const Place& place) const {
    return Operand{.kind = OperandKind::Move, .place = place, .constant = {}};
}

Operand FunctionLowerer::binding_of(const Place& place, sema::TypeRef type) {
    const OperandKind kind = copy_.is_copy(type) ? OperandKind::Copy : OperandKind::Destructure;
    return Operand{.kind = kind, .place = place, .constant = {}};
}

Operand FunctionLowerer::unit_operand() {
    return builder_.constant_operand(
        Constant{.kind = ConstKind::Unit, .type = primitive(sema::TypeKind::Void)}
    );
}

Operand FunctionLowerer::bool_operand(bool value) {
    return builder_.constant_operand(
        Constant{
            .kind = ConstKind::Bool,
            .type = primitive(sema::TypeKind::Bool),
            .bits = value ? 1U : 0U,
        }
    );
}

Operand FunctionLowerer::int_operand(std::uint64_t value, sema::TypeRef type) {
    return builder_.constant_operand(Constant{.kind = ConstKind::Int, .type = type, .bits = value});
}

sema::TypeRef FunctionLowerer::place_type(const Place& place) const {
    const auto projections = body_.projections_of(place);
    if (projections.empty()) {
        return body_.locals[place.local.value].type;
    }
    return projections.back().type;
}

sema::TypeRef FunctionLowerer::operand_type(const Operand& operand) const {
    if (operand.kind == OperandKind::Constant) {
        return body_.constant(operand.constant).type;
    }
    return place_type(operand.place);
}

bool FunctionLowerer::needs_coercion(sema::TypeRef from, sema::TypeRef to) const {
    if (!from.valid() || !to.valid() || from == to) {
        return false;
    }

    const sema::TypeKind source = kind(from);
    const sema::TypeKind target = kind(to);

    if (source == sema::TypeKind::RefMut && target == sema::TypeKind::Ref) {
        return true;
    }
    if (source == sema::TypeKind::CStringView && target == sema::TypeKind::Raw) {
        return kind(body_.types.inner(to)) == sema::TypeKind::CChar;
    }
    if (is_unsized_target(target)) {
        return source == sema::TypeKind::SliceMut || source == sema::TypeKind::Array ||
            sema::is_reference(source);
    }
    return sema::is_reference(source) && sema::is_slice(target);
}

Operand FunctionLowerer::coerce_operand(
    const Operand& operand,
    sema::TypeRef from,
    sema::TypeRef to,
    base::Span span
) {
    if (!needs_coercion(from, to)) {
        return operand;
    }

    const LocalId temp = new_temp(to);
    builder_.emit(
        span,
        Assign{
            .dest = builder_.place(temp),
            .value = Cast{.kind = CastKind::Coerce, .operand = operand, .target = to},
        }
    );
    return operand_of(builder_.place(temp), to);
}

void FunctionLowerer::assign(
    const Place& dest,
    sema::TypeRef dest_type,
    Rvalue value,
    sema::TypeRef value_type,
    base::Span span
) {
    if (!needs_coercion(value_type, dest_type)) {
        builder_.emit(span, Assign{.dest = dest, .value = value});
        return;
    }

    const LocalId temp = new_temp(value_type);
    builder_.emit(span, Assign{.dest = builder_.place(temp), .value = value});

    const Operand source = move_of(builder_.place(temp));
    builder_.emit(
        span,
        Assign{
            .dest = dest,
            .value = Cast{.kind = CastKind::Coerce, .operand = source, .target = dest_type},
        }
    );
}

void FunctionLowerer::assign_unit(const Place& dest, sema::TypeRef dest_type, base::Span span) {
    const sema::TypeKind dest_kind = kind(dest_type);
    if (dest_kind == sema::TypeKind::Void || dest_kind == sema::TypeKind::Never) {
        return;
    }
    builder_.emit(span, Assign{.dest = dest, .value = Use{.operand = unit_operand()}});
}

void FunctionLowerer::assign_unsupported(
    const Place& dest,
    sema::TypeRef dest_type,
    front::ExprId id,
    std::string_view what
) {
    report_unsupported(span_of(id), what);
    static_cast<void>(dest_type);
    builder_.emit(span_of(id), Assign{.dest = dest, .value = Unsupported{.expr = id}});
}

Constant
FunctionLowerer::literal_constant(const front::Literal& literal, sema::TypeRef type, bool negated) {
    Constant constant{.kind = ConstKind::Int, .type = type};

    switch (literal.kind) {
    case front::LiteralKind::Integer: {
        if (sema::is_float(kind(type))) {
            const double value = static_cast<double>(literal.integer());
            constant.kind = ConstKind::Float;
            constant.bits = std::bit_cast<std::uint64_t>(negated ? -value : value);
            break;
        }
        constant.bits = negated ? 0 - literal.integer() : literal.integer();
        break;
    }
    case front::LiteralKind::Float: {
        const double value = literal.real();
        constant.kind = ConstKind::Float;
        constant.bits = std::bit_cast<std::uint64_t>(negated ? -value : value);
        break;
    }
    case front::LiteralKind::String:
    case front::LiteralKind::CString:
        constant.kind = ConstKind::Str;
        constant.text = builder_.add_text(ast_.strings[literal.bytes()]);
        break;
    case front::LiteralKind::Char:
        constant.kind = ConstKind::Char;
        constant.bits = literal.scalar();
        break;
    case front::LiteralKind::True:
    case front::LiteralKind::False:
        constant.kind = ConstKind::Bool;
        constant.bits = literal.kind == front::LiteralKind::True ? 1U : 0U;
        break;
    case front::LiteralKind::Null:
        constant.kind = ConstKind::Null;
        break;
    }

    return constant;
}

bool FunctionLowerer::folded_literal(front::ExprId id, Constant& out) {
    const front::ExprData& data = ast_.exprs[id].data;

    if (const auto* literal = std::get_if<front::LiteralExpr>(&data)) {
        out = literal_constant(literal->literal, type_of(id), false);
        return true;
    }

    const auto* unary = std::get_if<front::UnaryExpr>(&data);
    if (unary == nullptr || unary->op != front::UnaryOp::Negate) {
        return false;
    }

    const auto* inner = std::get_if<front::LiteralExpr>(&ast_.exprs[unary->operand].data);
    const bool numeric = inner != nullptr &&
        (inner->literal.kind == front::LiteralKind::Integer ||
         inner->literal.kind == front::LiteralKind::Float);
    if (!numeric) {
        return false;
    }

    out = literal_constant(inner->literal, type_of(id), true);
    return true;
}

Operand FunctionLowerer::lower_operand(front::ExprId id) {
    if (!live()) {
        return unit_operand();
    }

    Constant constant;
    if (folded_literal(id, constant)) {
        return builder_.constant_operand(constant);
    }

    const sema::TypeRef type = type_of(id);
    if (is_place_expr(id)) {
        const Place place = lower_place(id);
        return operand_of(place, type);
    }

    const LocalId temp = new_temp(type);
    lower_into(builder_.place(temp), type, id);
    return operand_of(builder_.place(temp), type);
}

Operand FunctionLowerer::lower_operand_as(front::ExprId id, sema::TypeRef target) {
    const Operand operand = lower_operand(id);
    return coerce_operand(operand, type_of(id), target, span_of(id));
}

}
