#include <variant>

#include "lower/expr/adt.hpp"
#include "lower/lowerer.hpp"
#include "types/adt/variant.hpp"

namespace mosaic::mir {

void FunctionLowerer::lower_variant_into(
    const Place& dest,
    sema::TypeRef dest_type,
    front::ExprId id,
    sema::VariantRef variant,
    std::span<const front::ExprId> args
) {
    const sema::TypeRef type = type_of(id);
    const sema::AdtInfo* info = adt_info_of(typed_, body_.types, type);
    if (info == nullptr) {
        assign_unsupported(dest, dest_type, id, "this constructor");
        return;
    }

    const auto payloads = payloads_of(typed_, *info, true, variant.index);
    const std::size_t mark = operands_.size();

    for (std::size_t i = 0; i < args.size(); ++i) {
        const sema::TypeRef expected = i < payloads.size()
            ? instantiate_payload(body_.types, *info, type, payloads[i].type)
            : type_of(args[i]);
        const Operand operand = lower_operand_as(args[i], expected);
        operands_.push_back(operand);
    }

    if (args.empty() && payloads.size() == 1) {
        operands_.push_back(unit_operand());
    }

    const List<Operand> list = builder_.add_operands(
        std::span<const Operand>(operands_).subspan(mark, operands_.size() - mark)
    );
    operands_.resize(mark);

    assign(
        dest,
        dest_type,
        Aggregate{
            .kind = AggregateKind::Variant,
            .type = type,
            .variant = variant.index,
            .operands = list,
        },
        type,
        span_of(id)
    );
}

void FunctionLowerer::lower_struct_literal_into(
    const Place& dest,
    sema::TypeRef dest_type,
    front::ExprId id,
    const front::StructLiteralExpr& expr
) {
    const sema::Resolution& path = res_.of(expr.path);
    const sema::TypeRef type = type_of(id);
    const sema::AdtInfo* info = adt_info_of(typed_, body_.types, type);

    sema::VariantRef variant;
    if (path.kind == sema::ResKind::Item || path.kind == sema::ResKind::Builtin) {
        variant = sema::variant_of(package_, typed_.adts, sema::DefId{path.id});
    }

    if (info == nullptr || (info->is_enum && !variant.valid())) {
        assign_unsupported(dest, dest_type, id, "this struct literal");
        return;
    }

    const auto payloads = payloads_of(typed_, *info, variant.valid(), variant.index);
    const auto inits = ast_.field_inits[expr.fields];
    const std::size_t mark = operands_.size();
    const bool union_literal = info->is_union && !variant.valid();
    operands_.resize(mark + (union_literal ? 1 : payloads.size()));

    std::uint32_t union_field = 0;
    std::size_t written = 0;

    for (std::uint32_t i = 0; i < inits.size(); ++i) {
        std::size_t index = payloads.size();
        for (std::size_t j = 0; j < payloads.size(); ++j) {
            if (payloads[j].name == inits[i].name) {
                index = j;
                break;
            }
        }
        if (index == payloads.size()) {
            continue;
        }

        const sema::TypeRef expected =
            instantiate_payload(body_.types, *info, type, payloads[index].type);

        Operand operand;
        if (inits[i].value.valid()) {
            operand = lower_operand_as(inits[i].value, expected);
        } else {
            const sema::Resolution& shorthand = res_.field_inits[expr.fields.start + i];
            const std::size_t chain = proj_.size();
            const LocalId root = root_of_local(shorthand.id);
            const Place source = finish_place(root, chain);
            const sema::TypeRef held = place_type(source);
            operand = operand_of(source, held);
            operand = coerce_operand(operand, held, expected, inits[i].span);
        }

        if (union_literal) {
            union_field = static_cast<std::uint32_t>(index);
            operands_[mark] = operand;
            ++written;
        } else {
            operands_[mark + index] = operand;
        }
    }

    if (union_literal && written != 1) {
        operands_.resize(mark);
        assign_unsupported(dest, dest_type, id, "this union initializer");
        return;
    }

    const std::size_t count = union_literal ? 1 : payloads.size();
    const List<Operand> list =
        builder_.add_operands(std::span<const Operand>(operands_).subspan(mark, count));
    operands_.resize(mark);

    assign(
        dest,
        dest_type,
        Aggregate{
            .kind = variant.valid() ? AggregateKind::Variant : AggregateKind::Struct,
            .type = type,
            .variant = variant.index,
            .field = union_field,
            .operands = list,
        },
        type,
        span_of(id)
    );
}

void FunctionLowerer::lower_array_into(
    const Place& dest,
    sema::TypeRef dest_type,
    front::ExprId id,
    const front::ArrayExpr& expr
) {
    const sema::TypeRef type = type_of(id);
    if (kind(type) != sema::TypeKind::Array) {
        assign_unsupported(dest, dest_type, id, "this array literal");
        return;
    }

    const sema::TypeRef element = body_.types.element(type);
    if (expr.repeat) {
        const Operand value = lower_operand_as(expr.value, element);
        const std::uint64_t count = body_.types.array_length(type);
        bool zero = false;
        if (value.kind == OperandKind::Constant) {
            const Constant& constant = body_.constant(value.constant);
            zero = constant.bits == 0 && constant.kind != ConstKind::Str &&
                constant.kind != ConstKind::Item;
        }
        if (zero) {
            assign(dest, dest_type, Zero{.type = type}, type, span_of(id));
        } else {
            assign(
                dest,
                dest_type,
                ArrayRepeat{.value = value, .type = type, .count = count},
                type,
                span_of(id)
            );
        }
        return;
    }

    const std::size_t mark = operands_.size();
    for (const front::ExprId item : ast_.expr_lists[expr.elements]) {
        const Operand operand = lower_operand_as(item, element);
        operands_.push_back(operand);
    }

    const List<Operand> list = builder_.add_operands(
        std::span<const Operand>(operands_).subspan(mark, operands_.size() - mark)
    );
    operands_.resize(mark);

    assign(
        dest,
        dest_type,
        Aggregate{.kind = AggregateKind::Array, .type = type, .operands = list},
        type,
        span_of(id)
    );
}

}
