#include <format>
#include <optional>
#include <variant>

#include "lower/expr/adt.hpp"
#include "lower/lowerer.hpp"
#include "types/core/errors.hpp"
#include "types/lower/const_eval.hpp"

namespace mosaic::mir {

bool FunctionLowerer::is_length_field(front::ExprId id) const {
    const auto* field = std::get_if<front::FieldExpr>(&ast_.exprs[id].data);
    if (field == nullptr || res_.of(id).resolved() || !field->base.valid()) {
        return false;
    }

    sema::TypeRef base = type_of(field->base);
    while (sema::is_reference(kind(base))) {
        base = body_.types.inner(base);
    }

    const sema::TypeKind base_kind = kind(base);
    const bool sequence = sema::is_slice(base_kind) || base_kind == sema::TypeKind::Array;
    return sequence && text(field->name) == "length";
}

bool FunctionLowerer::is_place_expr(front::ExprId id) const {
    const front::ExprData& data = ast_.exprs[id].data;

    if (std::holds_alternative<front::NameExpr>(data) ||
        std::holds_alternative<front::SelfExpr>(data)) {
        const sema::ResKind resolved = res_.of(id).kind;
        return resolved == sema::ResKind::Local || resolved == sema::ResKind::Field;
    }

    if (std::holds_alternative<front::FieldExpr>(data)) {
        return !res_.of(id).resolved() && !is_length_field(id);
    }

    if (std::holds_alternative<front::IndexExpr>(data)) {
        return true;
    }

    const auto* unary = std::get_if<front::UnaryExpr>(&data);
    return unary != nullptr && unary->op == front::UnaryOp::Deref;
}

sema::TypeRef FunctionLowerer::current_type(LocalId root, std::size_t mark) const {
    if (proj_.size() > mark) {
        return proj_.back().type;
    }
    return body_.locals[root.value].type;
}

sema::TypeRef FunctionLowerer::peel_references(LocalId root, std::size_t mark) {
    sema::TypeRef type = current_type(root, mark);

    while (sema::is_reference(kind(type))) {
        const sema::TypeRef inner = body_.types.inner(type);
        proj_.push_back(Projection{.kind = ProjectionKind::Deref, .type = inner});
        type = inner;
    }
    return type;
}

Place FunctionLowerer::snapshot_place(LocalId root, std::size_t mark) {
    const std::span<const Projection> chain(proj_.data() + mark, proj_.size() - mark);
    return builder_.place(root, chain);
}

Place FunctionLowerer::finish_place(LocalId root, std::size_t mark) {
    const Place place = snapshot_place(root, mark);
    proj_.resize(mark);
    return place;
}

Place FunctionLowerer::lower_place(front::ExprId id) {
    const std::size_t mark = proj_.size();
    const LocalId root = build_place(id, mark);
    return finish_place(root, mark);
}

LocalId FunctionLowerer::materialize(front::ExprId id) {
    const sema::TypeRef type = type_of(id);
    const LocalId temp = new_temp(type);
    lower_into(builder_.place(temp), type, id);
    return temp;
}

LocalId FunctionLowerer::base_root(front::ExprId id, std::size_t mark) {
    if (is_place_expr(id)) {
        return build_place(id, mark);
    }
    return materialize(id);
}

LocalId FunctionLowerer::build_place(front::ExprId id, std::size_t mark) {
    const DepthGuard guard(*this);
    if (!guard.ok()) {
        report(lower_error::depth, span_of(id), "expression nesting is too deep to lower");
        return new_temp(type_of(id));
    }

    const front::ExprData& data = ast_.exprs[id].data;

    if (std::holds_alternative<front::NameExpr>(data) ||
        std::holds_alternative<front::SelfExpr>(data)) {
        const sema::Resolution& resolution = res_.of(id);
        if (resolution.kind == sema::ResKind::Field) {
            return build_self_field(resolution, mark);
        }
        return root_of_local(resolution.id);
    }

    if (std::holds_alternative<front::FieldExpr>(data)) {
        return build_field(id, mark);
    }
    if (std::holds_alternative<front::IndexExpr>(data)) {
        return build_index(id, mark);
    }
    return build_deref(id, mark);
}

LocalId FunctionLowerer::build_self_field(const sema::Resolution& resolution, std::size_t mark) {
    const LocalId root = root_of_local(0);
    const sema::TypeRef self = peel_references(root, mark);

    const sema::AdtInfo* info = typed_.adts.find(sema::DefId{resolution.aux});
    if (info == nullptr || resolution.id < info->field_base) {
        report_unsupported({}, "a field of `self`");
        return root;
    }

    const std::uint32_t index = resolution.id - info->field_base;
    const auto fields = typed_.adts.fields(*info);
    if (index >= fields.size()) {
        report_unsupported({}, "a field of `self`");
        return root;
    }

    const sema::TypeRef type = instantiate_payload(body_.types, *info, self, fields[index].type);
    proj_.push_back(Projection{.kind = ProjectionKind::Field, .value = index, .type = type});
    return root;
}

LocalId FunctionLowerer::build_field(front::ExprId id, std::size_t mark) {
    const auto& field = std::get<front::FieldExpr>(ast_.exprs[id].data);
    const LocalId root = base_root(field.base, mark);
    const sema::TypeRef base = peel_references(root, mark);

    const sema::AdtInfo* info = adt_info_of(typed_, body_.types, base);
    const std::uint32_t index = facts_.members[id.value];
    const auto fields =
        info != nullptr ? typed_.adts.fields(*info) : std::span<const sema::Payload>();

    if (info == nullptr || info->is_enum || index >= fields.size()) {
        report_unsupported(span_of(id), "this field access");
        return root;
    }

    const sema::TypeRef type = instantiate_payload(body_.types, *info, base, fields[index].type);
    proj_.push_back(Projection{.kind = ProjectionKind::Field, .value = index, .type = type});
    return root;
}

LocalId FunctionLowerer::build_deref(front::ExprId id, std::size_t mark) {
    const auto& unary = std::get<front::UnaryExpr>(ast_.exprs[id].data);
    const LocalId root = base_root(unary.operand, mark);
    const sema::TypeRef pointer = current_type(root, mark);
    const sema::TypeKind pointer_kind = kind(pointer);

    if (!sema::is_reference(pointer_kind) && pointer_kind != sema::TypeKind::Raw) {
        report_unsupported(span_of(id), "this dereference");
        return root;
    }

    proj_.push_back(Projection{.kind = ProjectionKind::Deref, .type = body_.types.inner(pointer)});
    return root;
}

std::optional<std::uint64_t> FunctionLowerer::constant_index(front::ExprId index) const {
    if (!index.valid()) {
        return std::nullopt;
    }
    return sema::ConstEval(ctx_.resolved, ctx_.interner).eval(unit_, index);
}

LocalId FunctionLowerer::index_local(front::ExprId index) {
    const sema::TypeRef usize = primitive(sema::TypeKind::Usize);
    const Operand operand = lower_operand_as(index, usize);

    const bool plain =
        operand.kind != OperandKind::Constant && body_.projections_of(operand.place).empty();
    if (plain) {
        return operand.place.local;
    }

    const LocalId temp = new_temp(usize);
    builder_.emit(
        span_of(index),
        Assign{.dest = builder_.place(temp), .value = Use{.operand = operand}}
    );
    return temp;
}

void FunctionLowerer::emit_bounds_check(const Place& base, LocalId index, base::Span span) {
    const sema::TypeRef usize = primitive(sema::TypeKind::Usize);
    const sema::TypeRef boolean = primitive(sema::TypeKind::Bool);

    const LocalId length = new_temp(usize);
    builder_.emit(span, Assign{.dest = builder_.place(length), .value = Len{.place = base}});

    const LocalId inside = new_temp(boolean);
    const Operand position = operand_of(builder_.place(index), usize);
    const Operand limit = operand_of(builder_.place(length), usize);
    builder_.emit(
        span,
        Assign{
            .dest = builder_.place(inside),
            .value = Binary{.op = BinaryOp::Lt, .lhs = position, .rhs = limit},
        }
    );

    const BlockId next = builder_.new_block();
    builder_.terminate(
        span,
        Branch{
            .condition = operand_of(builder_.place(inside), boolean),
            .then_block = next,
            .else_block = builder_.trap_block(TrapKind::BoundsCheck),
        }
    );
    static_cast<void>(builder_.enter(next));
}

LocalId FunctionLowerer::build_index(front::ExprId id, std::size_t mark) {
    const auto& index = std::get<front::IndexExpr>(ast_.exprs[id].data);
    const LocalId root = base_root(index.base, mark);
    const sema::TypeRef base = peel_references(root, mark);
    const sema::TypeKind base_kind = kind(base);

    const bool array = base_kind == sema::TypeKind::Array;
    const bool text = base_kind == sema::TypeKind::String ||
        base_kind == sema::TypeKind::StringView || base_kind == sema::TypeKind::ByteView;
    if (!array && !text && !sema::is_slice(base_kind)) {
        report_unsupported(span_of(id), "indexing this type");
        return root;
    }

    const LocalId position = index_local(index.index);
    bool checked = true;
    if (array) {
        const std::optional<std::uint64_t> constant = constant_index(index.index);
        if (constant && body_.types.array_length_concrete(base)) {
            const std::uint64_t length = body_.types.array_length(base);
            checked = false;
            if (*constant >= length) {
                report(
                    sema::type_error::index_range,
                    span_of(index.index),
                    std::format(
                        "index {} is out of range for an array of length {}",
                        *constant,
                        length
                    )
                );
            }
        }
    }
    if (checked) {
        emit_bounds_check(snapshot_place(root, mark), position, span_of(id));
    }

    proj_.push_back(
        Projection{
            .kind = ProjectionKind::Index,
            .checked = checked,
            .value = position.value,
            .type = text ? primitive(sema::TypeKind::U8) : body_.types.element(base),
        }
    );
    return root;
}

Place FunctionLowerer::lower_scrutinee(front::ExprId id, sema::TypeRef& type) {
    type = type_of(id);

    if (is_place_expr(id)) {
        return lower_place(id);
    }
    return builder_.place(materialize(id));
}

Place FunctionLowerer::peeled(const Place& place, sema::TypeRef& type) {
    Place current = place;

    while (sema::is_reference(kind(type))) {
        const sema::TypeRef inner = body_.types.inner(type);
        current =
            builder_.project(current, Projection{.kind = ProjectionKind::Deref, .type = inner});
        type = inner;
    }
    return current;
}

void FunctionLowerer::lower_field_into(
    const Place& dest,
    sema::TypeRef dest_type,
    front::ExprId id,
    const front::FieldExpr& expr
) {
    const sema::Resolution& resolution = res_.of(id);
    if (resolution.resolved()) {
        lower_name_into(dest, dest_type, id, resolution);
        return;
    }

    if (is_length_field(id)) {
        const std::size_t mark = proj_.size();
        const LocalId root = base_root(expr.base, mark);
        static_cast<void>(peel_references(root, mark));
        const Place place = finish_place(root, mark);
        assign(dest, dest_type, Len{.place = place}, type_of(id), span_of(id));
        return;
    }

    const Place place = lower_place(id);
    assign(
        dest,
        dest_type,
        Use{.operand = operand_of(place, type_of(id))},
        type_of(id),
        span_of(id)
    );
}

void FunctionLowerer::lower_slice_into(
    const Place& dest,
    sema::TypeRef dest_type,
    front::ExprId id,
    const front::SliceExpr& expr
) {
    const sema::TypeRef usize = primitive(sema::TypeKind::Usize);
    const base::Span span = span_of(id);

    const std::size_t mark = proj_.size();
    const LocalId root = base_root(expr.base, mark);
    const sema::TypeRef base = peel_references(root, mark);
    const Place place = finish_place(root, mark);

    const sema::TypeKind base_kind = kind(base);
    const bool sliceable = base_kind == sema::TypeKind::Array || sema::is_slice(base_kind) ||
        base_kind == sema::TypeKind::String || base_kind == sema::TypeKind::StringView ||
        base_kind == sema::TypeKind::ByteView;
    if (!sliceable) {
        assign_unsupported(dest, dest_type, id, "slicing this type");
        return;
    }

    Operand lower = int_operand(0, usize);
    bool lower_is_zero = true;
    if (expr.lower.valid()) {
        lower = lower_operand_as(expr.lower, usize);

        Constant folded;
        lower_is_zero =
            folded_literal(expr.lower, folded) && folded.kind == ConstKind::Int && folded.bits == 0;
    }

    const sema::TypeRef boolean = primitive(sema::TypeKind::Bool);
    const LocalId length = new_temp(usize);
    builder_.emit(span, Assign{.dest = builder_.place(length), .value = Len{.place = place}});
    const Operand limit = operand_of(builder_.place(length), usize);

    Operand upper = limit;
    if (expr.upper.valid()) {
        upper = lower_operand_as(expr.upper, usize);
    }

    BlockId trap;
    if (expr.upper.valid()) {
        const BlockId upper_ok = builder_.new_block();
        trap = builder_.trap_block(TrapKind::SliceRange);

        const LocalId fits = new_temp(boolean);
        builder_.emit(
            span,
            Assign{
                .dest = builder_.place(fits),
                .value = Binary{.op = BinaryOp::Le, .lhs = upper, .rhs = limit},
            }
        );

        builder_.terminate(
            span,
            Branch{
                .condition = operand_of(builder_.place(fits), boolean),
                .then_block = upper_ok,
                .else_block = trap,
            }
        );
        static_cast<void>(builder_.enter(upper_ok));
    }

    if (!lower_is_zero) {
        if (!trap.valid()) {
            trap = builder_.trap_block(TrapKind::SliceRange);
        }

        const LocalId ordered = new_temp(boolean);
        builder_.emit(
            span,
            Assign{
                .dest = builder_.place(ordered),
                .value = Binary{.op = BinaryOp::Le, .lhs = lower, .rhs = upper},
            }
        );

        const BlockId lower_ok = builder_.new_block();
        builder_.terminate(
            span,
            Branch{
                .condition = operand_of(builder_.place(ordered), boolean),
                .then_block = lower_ok,
                .else_block = trap,
            }
        );
        static_cast<void>(builder_.enter(lower_ok));
    }

    const bool is_mut =
        base_kind == sema::TypeKind::SliceMut || kind(type_of(id)) == sema::TypeKind::SliceMut;
    assign(
        dest,
        dest_type,
        Subslice{.place = place, .lower = lower, .upper = upper, .is_mut = is_mut},
        type_of(id),
        span
    );
}

}
