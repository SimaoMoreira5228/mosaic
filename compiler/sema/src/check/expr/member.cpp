#include <format>
#include <initializer_list>
#include <span>
#include <string>
#include <variant>
#include <vector>

#include "check/body/checker.hpp"
#include "report/report.hpp"
#include "types/core/errors.hpp"

namespace mosaic::sema {

namespace {

constexpr std::size_t max_deref_steps = 8;

}

TypeRef BodyChecker::peel_references(TypeRef type) {
    TypeRef current = infer_.resolve(type);

    for (std::size_t step = 0; step < max_deref_steps && is_reference(types_.kind(current));
         ++step) {
        current = infer_.resolve(types_.inner(current));
    }

    return current;
}

TypeRef BodyChecker::check_struct_literal(front::ExprId id, const front::StructLiteralExpr& expr) {
    const Resolution& path = res_.of(expr.path);
    const auto inits = ast().field_inits[expr.fields];

    VariantRef variant;
    DefId adt;
    if (path.kind == ResKind::Item || path.kind == ResKind::Builtin) {
        const DefId def{path.id};
        variant = variant_of(def);
        const bool plain_struct =
            package_.defs[def].kind == DefKind::Struct || ctx_.typed.prelude.is_tuple(def);
        adt = variant.valid() ? variant.adt : (plain_struct ? def : DefId{});
    } else if (path.kind == ResKind::SelfType) {
        const AdtInfo* candidate = ctx_.typed.adts.find(DefId{path.id});
        adt = candidate != nullptr && !candidate->is_enum ? DefId{path.id} : DefId{};
    }

    const AdtInfo* info = ctx_.typed.adts.find(adt);
    if (info == nullptr) {
        for (std::uint32_t i = 0; i < inits.size(); ++i) {
            const TypeRef value = inits[i].value.valid()
                ? check_expr(inits[i].value)
                : value_of(res_.field_inits[expr.fields.start + i], inits[i].span, {});
            static_cast<void>(value);
        }
        return primitive(TypeKind::Error);
    }

    const auto* named = std::get_if<front::NameExpr>(&ast().exprs[expr.path].data);
    const auto given =
        named != nullptr ? ast().type_lists[named->generics] : std::span<const front::TypeId>();
    const bool use_given = given.size() == info->param_count;
    const bool use_self = path.kind == ResKind::SelfType && self_.valid() &&
        kind(self_) == TypeKind::Adt && types_.adt_def(infer_.resolve(self_)) == adt;

    const std::size_t mark = scratch_.size();
    for (std::uint32_t i = 0; i < info->param_count; ++i) {
        bool is_const = false;
        if (info->unit != builtin_unit) {
            is_const = package_.ast(info->unit)
                           .generic_params[front::List<front::GenericParam>{
                               .start = info->param_base + i,
                               .count = 1,
                           }][0]
                           .is_const;
        }
        TypeRef arg = is_const ? infer_.fresh(VarKind::Const) : fresh();
        if (use_given && !given.empty()) {
            arg = out_.ast_types[given[i].value];
        } else if (use_self) {
            arg = types_.args(infer_.resolve(self_))[i];
        }
        scratch_.push_back(arg);
    }

    const auto args = std::span<const TypeRef>(scratch_).subspan(mark);
    const TypeRef result = types_.adt(adt, args);

    Substitution subst(types_);
    subst.add(info->unit, info->param_base, args);
    add_bounds(
        info->unit,
        front::List<front::GenericParam>{info->param_base, info->param_count},
        mark,
        span_of(id)
    );
    scratch_.resize(mark);

    std::span<const Payload> payload;
    if (variant.valid()) {
        const VariantInfo& data = ctx_.typed.adts.variants_of(*info)[variant.index];
        warn_deprecated_variant(data, span_of(expr.path));
        payload = ctx_.typed.adts.payload(data);
        if (data.kind != front::VariantKind::Struct) {
            error(
                type_error::mismatch,
                span_of(id),
                std::format("variant `{}` is not a struct variant", text(data.name))
            );
        }
    } else {
        payload = ctx_.typed.adts.fields(*info);
    }

    std::vector<bool> seen(payload.size(), false);

    for (std::uint32_t i = 0; i < inits.size(); ++i) {
        const front::FieldInit& init = inits[i];

        std::size_t index = payload.size();
        for (std::size_t j = 0; j < payload.size(); ++j) {
            if (payload[j].name == init.name) {
                index = j;
                break;
            }
        }

        const TypeRef value = init.value.valid()
            ? check_expr(init.value)
            : value_of(res_.field_inits[expr.fields.start + i], init.span, {});

        if (index == payload.size()) {
            std::vector<base::Symbol> candidates;
            for (const Payload& field : payload) {
                candidates.push_back(field.name);
            }

            error(
                type_error::unknown_field,
                init.span,
                with_suggestion(
                    std::format("no field `{}` in `{}`", text(init.name), show(result)),
                    closest_name(text(init.name), candidates, ctx_.interner),
                    ctx_.interner
                )
            );
            continue;
        }

        if (seen[index]) {
            error(
                type_error::duplicate_field,
                init.span,
                std::format("field `{}` is initialized twice", text(init.name))
            );
        }
        seen[index] = true;

        if (!payload[index].deprecated.empty()) {
            warning(
                type_error::deprecated,
                init.name_span,
                std::format(
                    "field `{}` is deprecated: {}",
                    text(init.name),
                    payload[index].deprecated
                )
            );
        }

        const base::Span where = init.value.valid() ? span_of(init.value) : init.span;
        static_cast<void>(coerce(value, subst.apply(payload[index].type), where));
    }

    if (info->is_union && !variant.valid()) {
        std::size_t chosen = 0;
        for (const bool value : seen) {
            chosen += value ? 1 : 0;
        }
        if (chosen != 1) {
            error(
                type_error::mismatch,
                span_of(id),
                std::format("a union initializer of `{}` must set exactly one field", show(result))
            );
        }
    } else {
        std::string missing;
        for (std::size_t i = 0; i < payload.size(); ++i) {
            if (seen[i]) {
                continue;
            }
            missing += missing.empty() ? "" : ", ";
            missing += '`';
            missing += text(payload[i].name);
            missing += '`';
        }

        if (!missing.empty()) {
            error(
                type_error::missing_field,
                span_of(id),
                std::format("missing field(s) {} in initializer of `{}`", missing, show(result))
            );
        }
    }

    record(expr.path, result);
    return result;
}

TypeRef BodyChecker::check_field(front::ExprId id, const front::FieldExpr& expr) {
    const Resolution& resolution = res_.of(id);
    if (resolution.resolved()) {
        const std::string_view member = text(expr.name);
        return value_of(
            resolution,
            base::Span{
                expr.name_offset,
                expr.name_offset + static_cast<std::uint32_t>(member.size())
            },
            {}
        );
    }

    const TypeRef base = check_expr(expr.base);
    const FieldHit hit = find_field(base, expr.name, span_of(id));

    if (hit.found) {
        out_.members[id.value] = hit.index;
        if (!hit.deprecated.empty()) {
            const std::string_view member = text(expr.name);
            warning(
                type_error::deprecated,
                base::Span{
                    expr.name_offset,
                    expr.name_offset + static_cast<std::uint32_t>(member.size())
                },
                std::format("field `{}` is deprecated: {}", member, hit.deprecated)
            );
        }
        return hit.type;
    }
    if (hit.opaque) {
        return primitive(TypeKind::Error);
    }

    std::vector<base::Symbol> candidates;
    const TypeRef peeled = peel_references(base);
    const AdtInfo* info =
        kind(peeled) == TypeKind::Adt ? ctx_.typed.adts.find(types_.adt_def(peeled)) : nullptr;
    if (info != nullptr && !info->is_enum) {
        for (const Payload& field : ctx_.typed.adts.fields(*info)) {
            candidates.push_back(field.name);
        }
    }

    error(
        type_error::unknown_field,
        span_of(id),
        with_suggestion(
            std::format("no field `{}` on type `{}`", text(expr.name), show(base)),
            closest_name(text(expr.name), candidates, ctx_.interner),
            ctx_.interner
        )
    );
    return primitive(TypeKind::Error);
}

FieldHit BodyChecker::find_field(TypeRef base, base::Symbol name, base::Span span) {
    TypeRef current = infer_.resolve(base);

    for (std::size_t step = 0; step < max_deref_steps; ++step) {
        const TypeNode node = types_.node(current);

        if (node.kind == TypeKind::Error || node.kind == TypeKind::SelfParam) {
            return FieldHit::opaque_hit();
        }

        if (node.kind == TypeKind::Infer) {
            if (infer_.kind_of(node.a) == VarKind::General) {
                error(type_error::infer, span, "the type must be known to access a field");
            }
            return FieldHit::opaque_hit();
        }

        if (is_reference(node.kind)) {
            current = infer_.resolve(TypeRef{node.a});
            continue;
        }

        if (is_slice(node.kind) || node.kind == TypeKind::Array) {
            if (text(name) == "length") {
                return FieldHit::found_at(primitive(TypeKind::Usize), 0);
            }
            return FieldHit{};
        }

        if (node.kind != TypeKind::Adt) {
            return FieldHit{};
        }

        const AdtInfo* info = ctx_.typed.adts.find(DefId{node.a});
        if (info == nullptr || info->is_enum) {
            return FieldHit{};
        }

        const auto fields = ctx_.typed.adts.fields(*info);
        for (std::uint32_t i = 0; i < fields.size(); ++i) {
            if (fields[i].name != name) {
                continue;
            }

            Substitution subst(types_);
            const std::size_t mark = scratch_.size();
            for (const TypeRef arg : types_.args_of(node)) {
                scratch_.push_back(arg);
            }

            subst.add(
                info->unit,
                info->param_base,
                std::span<const TypeRef>(scratch_).subspan(mark)
            );
            scratch_.resize(mark);

            return FieldHit::found_at(subst.apply(fields[i].type), i, fields[i].deprecated);
        }

        return FieldHit{};
    }

    return FieldHit::opaque_hit();
}

std::optional<std::uint64_t> BodyChecker::constant_index(front::ExprId index) const {
    if (!index.valid()) {
        return std::nullopt;
    }

    return ConstEval(ctx_.resolved, ctx_.interner).eval(unit_, index);
}

TypeRef BodyChecker::index_operand(front::ExprId index) {
    const TypeRef actual = check_expr(index);
    static_cast<void>(coerce(actual, primitive(TypeKind::Usize), span_of(index)));
    return actual;
}

void BodyChecker::check_constant_bounds(
    TypeRef base,
    front::ExprId lower,
    front::ExprId upper,
    bool is_slice
) {
    if (kind(base) != TypeKind::Array) {
        return;
    }

    const TypeRef resolved = infer_.resolve(base);
    if (!types_.array_length_concrete(resolved)) {
        return;
    }
    const std::uint64_t length = types_.array_length(resolved);
    const auto low = constant_index(lower);
    const auto high = constant_index(upper);

    if (!is_slice) {
        if (low && *low >= length) {
            error(
                type_error::index_range,
                span_of(lower),
                std::format("index {} is out of range for an array of length {}", *low, length)
            );
        }
        return;
    }

    if (high && *high > length) {
        error(
            type_error::index_range,
            span_of(upper),
            std::format("slice end {} is out of range for an array of length {}", *high, length)
        );
    } else if (low && *low > length) {
        error(
            type_error::index_range,
            span_of(lower),
            std::format("slice start {} is out of range for an array of length {}", *low, length)
        );
    } else if (low && high && *low > *high) {
        error(
            type_error::index_range,
            span_of(lower),
            std::format("slice start {} is greater than its end {}", *low, *high)
        );
    }
}

TypeRef BodyChecker::check_index(front::ExprId id, const front::IndexExpr& expr) {
    const TypeRef base = check_expr(expr.base);
    static_cast<void>(index_operand(expr.index));

    const TypeRef peeled = peel_references(base);
    const TypeNode node = types_.node(peeled);

    if (node.kind == TypeKind::Array || is_slice(node.kind)) {
        check_constant_bounds(peeled, expr.index, front::ExprId{}, false);
        return TypeRef{node.a};
    }

    if (node.kind == TypeKind::String || node.kind == TypeKind::StringView ||
        node.kind == TypeKind::ByteView) {
        return primitive(TypeKind::U8);
    }

    const bool unknown = node.kind == TypeKind::Error || node.kind == TypeKind::Infer ||
        node.kind == TypeKind::Param || node.kind == TypeKind::SelfParam;
    const bool builtin =
        node.kind == TypeKind::Adt && package_.defs[DefId{node.a}].kind == DefKind::Builtin;
    if (unknown || builtin) {
        return primitive(TypeKind::Error);
    }

    if (node.kind == TypeKind::Adt && adt_has_class(DefId{node.a}, InterfaceClass::Opaque)) {
        return primitive(TypeKind::Error);
    }

    error(type_error::index, span_of(id), std::format("type `{}` cannot be indexed", show(base)));
    return primitive(TypeKind::Error);
}

TypeRef BodyChecker::check_slice(front::ExprId id, const front::SliceExpr& expr) {
    const TypeRef base = check_expr(expr.base);

    if (expr.lower.valid()) {
        static_cast<void>(index_operand(expr.lower));
    }
    if (expr.upper.valid()) {
        static_cast<void>(index_operand(expr.upper));
    }

    const TypeRef peeled = peel_references(base);
    const TypeNode node = types_.node(peeled);

    switch (node.kind) {
    case TypeKind::Array: {
        check_constant_bounds(peeled, expr.lower, expr.upper, true);
        return types_.slice(TypeRef{node.a}, kind(base) == TypeKind::RefMut);
    }
    case TypeKind::Slice:
    case TypeKind::SliceMut:
        return types_.slice(TypeRef{node.a}, node.kind == TypeKind::SliceMut);
    case TypeKind::StringView:
    case TypeKind::String:
        return primitive(TypeKind::StringView);
    case TypeKind::ByteView:
        return primitive(TypeKind::ByteView);
    case TypeKind::Error:
    case TypeKind::Infer:
    case TypeKind::Param:
    case TypeKind::Adt:
        return primitive(TypeKind::Error);
    default:
        break;
    }

    error(type_error::index, span_of(id), std::format("type `{}` cannot be sliced", show(base)));
    return primitive(TypeKind::Error);
}

TypeRef BodyChecker::check_range(const front::RangeExpr& expr) {
    TypeRef first;

    for (const front::ExprId bound : {expr.lower, expr.upper}) {
        if (!bound.valid()) {
            continue;
        }

        const TypeRef type = check_expr(bound);
        if (!first.valid()) {
            first = type;
            continue;
        }
        static_cast<void>(coerce(type, first, span_of(bound)));
    }

    return primitive(TypeKind::Error);
}

}
