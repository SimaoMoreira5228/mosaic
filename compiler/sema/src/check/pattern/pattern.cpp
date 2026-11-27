#include <format>
#include <span>
#include <string>
#include <variant>
#include <vector>

#include "check/body/checker.hpp"
#include "report/report.hpp"
#include "types/core/errors.hpp"

namespace mosaic::sema {

void BodyChecker::bind_local_type(std::uint32_t local, TypeRef type, base::Span span) {
    if (local >= locals_.size()) {
        return;
    }

    if (!locals_[local].valid()) {
        locals_[local] = type;
        return;
    }

    if (!infer_.unify(locals_[local], type)) {
        error(
            type_error::mismatch,
            span,
            std::format(
                "binding has type `{}` here but `{}` in another alternative",
                show(type),
                show(locals_[local])
            )
        );
    }
}

TypeRef BodyChecker::adt_for_variant(VariantRef variant, TypeRef expected, base::Span span) {
    const AdtInfo* info = ctx_.typed.adts.find(variant.adt);
    if (info == nullptr) {
        return primitive(TypeKind::Error);
    }

    const std::size_t mark = scratch_.size();
    for (std::uint32_t i = 0; i < info->param_count; ++i) {
        scratch_.push_back(fresh());
    }

    const TypeRef adt = types_.adt(variant.adt, std::span<const TypeRef>(scratch_).subspan(mark));
    scratch_.resize(mark);

    const TypeRef peeled = peel_references(expected);
    if (!infer_.unify(peeled, adt)) {
        error(
            type_error::mismatch,
            span,
            std::format("mismatched types: expected `{}`, found `{}`", show(peeled), show(adt))
        );
    }

    return adt;
}

std::vector<TypeRef> BodyChecker::payload_types(TypeRef adt, std::span<const Payload> payload) {
    std::vector<TypeRef> result;
    result.reserve(payload.size());

    const AdtInfo* info = ctx_.typed.adts.find(types_.adt_def(adt));
    if (info == nullptr) {
        result.assign(payload.size(), primitive(TypeKind::Error));
        return result;
    }

    Substitution subst(types_);
    const std::size_t mark = scratch_.size();
    for (const TypeRef arg : types_.args(adt)) {
        scratch_.push_back(arg);
    }

    subst.add(info->unit, info->param_base, std::span<const TypeRef>(scratch_).subspan(mark));
    scratch_.resize(mark);

    for (const Payload& item : payload) {
        result.push_back(subst.apply(item.type));
    }
    return result;
}

void BodyChecker::check_pattern(front::PatternId id, TypeRef expected) {
    if (!id.valid()) {
        return;
    }

    const DepthGuard guard(*this);
    if (!guard.ok()) {
        return;
    }

    out_.patterns[id.value] = expected;
    touched_patterns_.push_back(id);

    const front::Pattern& pattern = ast().patterns[id];
    const Resolution& resolution = res_.patterns[id.value];

    if (const auto* binding = std::get_if<front::BindingPattern>(&pattern.data)) {
        if (resolution.kind == ResKind::Builtin) {
            check_constructor(id, resolution, {}, expected, pattern.span);
        } else if (resolution.kind == ResKind::Local) {
            const bool borrowed = binding->mode != front::BindingMode::Value;
            const TypeRef bound = borrowed
                ? types_.ref(expected, binding->mode == front::BindingMode::RefMut)
                : expected;
            bind_local_type(resolution.id, bound, pattern.span);
        }
    } else if (const auto* literal = std::get_if<front::LiteralPattern>(&pattern.data)) {
        check_literal_pattern(id, *literal, expected);
    } else if (const auto* path = std::get_if<front::PathPattern>(&pattern.data)) {
        static_cast<void>(path);
        check_constructor(id, resolution, {}, expected, pattern.span);
    } else if (const auto* variant = std::get_if<front::VariantPattern>(&pattern.data)) {
        check_constructor(
            id,
            resolution,
            ast().pattern_lists[variant->elements],
            expected,
            pattern.span
        );
    } else if (const auto* record = std::get_if<front::StructPattern>(&pattern.data)) {
        check_struct_pattern(id, *record, expected);
    } else if (const auto* alternatives = std::get_if<front::OrPattern>(&pattern.data)) {
        for (const front::PatternId alternative : ast().pattern_lists[alternatives->alternatives]) {
            check_pattern(alternative, expected);
        }
    }
}

void BodyChecker::check_literal_pattern(
    front::PatternId id,
    const front::LiteralPattern& pattern,
    TypeRef expected
) {
    const base::Span span = ast().patterns[id].span;
    const TypeRef literal = literal_type(pattern.literal, pattern.negated, span);
    static_cast<void>(coerce(literal, peel_references(expected), span));
}

void BodyChecker::check_constructor(
    front::PatternId id,
    const Resolution& resolution,
    std::span<const front::PatternId> elements,
    TypeRef expected,
    base::Span span
) {
    const bool is_def = resolution.kind == ResKind::Item || resolution.kind == ResKind::Builtin;
    const VariantRef variant = is_def ? variant_of(DefId{resolution.id}) : VariantRef{};
    static_cast<void>(id);

    if (!variant.valid()) {
        if (is_def) {
            error(type_error::pattern, span, "this pattern does not name an enum variant");
        }
        for (const front::PatternId element : elements) {
            check_pattern(element, primitive(TypeKind::Error));
        }
        return;
    }

    const TypeRef adt = adt_for_variant(variant, expected, span);
    const AdtInfo* info = ctx_.typed.adts.find(variant.adt);
    if (info == nullptr || kind(adt) != TypeKind::Adt) {
        for (const front::PatternId element : elements) {
            check_pattern(element, primitive(TypeKind::Error));
        }
        return;
    }

    const VariantInfo& data = ctx_.typed.adts.variants_of(*info)[variant.index];
    warn_deprecated_variant(data, span);
    const auto payload = ctx_.typed.adts.payload(data);
    const bool tuple_shape = data.kind == front::VariantKind::Tuple;

    if ((!tuple_shape && !elements.empty()) || (tuple_shape && elements.size() != payload.size())) {
        error(
            type_error::pattern,
            span,
            std::format(
                "variant `{}` has {} field(s), but the pattern has {}",
                text(data.name),
                tuple_shape ? payload.size() : 0,
                elements.size()
            )
        );
        for (const front::PatternId element : elements) {
            check_pattern(element, primitive(TypeKind::Error));
        }
        return;
    }

    const std::vector<TypeRef> types = payload_types(adt, payload);
    for (std::size_t i = 0; i < elements.size(); ++i) {
        check_pattern(elements[i], types[i]);
    }
}

void BodyChecker::check_struct_pattern(
    front::PatternId id,
    const front::StructPattern& pattern,
    TypeRef expected
) {
    const Resolution& resolution = res_.patterns[id.value];
    const base::Span span = ast().patterns[id].span;
    const auto fields = ast().field_patterns[pattern.fields];

    const bool is_def = resolution.kind == ResKind::Item || resolution.kind == ResKind::Builtin;
    VariantRef variant = is_def ? variant_of(DefId{resolution.id}) : VariantRef{};
    DefId adt_def = variant.adt;
    const bool is_struct = !variant.valid() && is_def &&
        (package_.defs[DefId{resolution.id}].kind == DefKind::Struct ||
         ctx_.typed.prelude.is_tuple(DefId{resolution.id}));
    if (is_struct || resolution.kind == ResKind::SelfType) {
        adt_def = DefId{resolution.id};
    }

    const AdtInfo* info = ctx_.typed.adts.find(adt_def);
    const auto shorthand = [&](std::size_t i) {
        return res_.field_patterns[pattern.fields.start + i];
    };

    if (info == nullptr || (info->is_enum && !variant.valid())) {
        for (std::size_t i = 0; i < fields.size(); ++i) {
            if (fields[i].pattern.valid()) {
                check_pattern(fields[i].pattern, primitive(TypeKind::Error));
            } else if (shorthand(i).kind == ResKind::Local) {
                bind_local_type(shorthand(i).id, primitive(TypeKind::Error), fields[i].span);
            }
        }
        return;
    }

    TypeRef adt;
    std::span<const Payload> payload;
    if (variant.valid()) {
        adt = adt_for_variant(variant, expected, span);
        const VariantInfo& data = ctx_.typed.adts.variants_of(*info)[variant.index];
        warn_deprecated_variant(data, span);
        payload = ctx_.typed.adts.payload(data);
    } else {
        const std::size_t mark = scratch_.size();
        for (std::uint32_t i = 0; i < info->param_count; ++i) {
            scratch_.push_back(fresh());
        }
        adt = types_.adt(adt_def, std::span<const TypeRef>(scratch_).subspan(mark));
        scratch_.resize(mark);

        const TypeRef peeled = peel_references(expected);
        if (!infer_.unify(peeled, adt)) {
            error(
                type_error::mismatch,
                span,
                std::format("mismatched types: expected `{}`, found `{}`", show(peeled), show(adt))
            );
        }
        payload = ctx_.typed.adts.fields(*info);
    }

    const std::vector<TypeRef> types = payload_types(adt, payload);
    std::vector<bool> seen(payload.size(), false);

    for (std::size_t i = 0; i < fields.size(); ++i) {
        std::size_t index = payload.size();
        for (std::size_t j = 0; j < payload.size(); ++j) {
            if (payload[j].name == fields[i].name) {
                index = j;
                break;
            }
        }

        if (index == payload.size()) {
            std::vector<base::Symbol> candidates;
            for (const Payload& field : payload) {
                candidates.push_back(field.name);
            }

            error(
                type_error::unknown_field,
                fields[i].span,
                with_suggestion(
                    std::format("no field `{}` in `{}`", text(fields[i].name), show(adt)),
                    closest_name(text(fields[i].name), candidates, ctx_.interner),
                    ctx_.interner
                )
            );
            continue;
        }

        seen[index] = true;
        warn_deprecated_field(
            payload[index],
            fields[i].name_span.empty() ? fields[i].span : fields[i].name_span
        );
        if (fields[i].pattern.valid()) {
            check_pattern(fields[i].pattern, types[index]);
        } else if (shorthand(i).kind == ResKind::Local) {
            bind_local_type(shorthand(i).id, types[index], fields[i].span);
        }
    }

    if (pattern.has_rest) {
        return;
    }

    std::string missing;
    for (std::size_t i = 0; i < payload.size(); ++i) {
        if (!seen[i]) {
            missing += missing.empty() ? "" : ", ";
            missing += std::format("`{}`", text(payload[i].name));
        }
    }

    if (!missing.empty()) {
        error(
            type_error::missing_field,
            span,
            std::format(
                "the pattern does not mention field(s) {}; use `..` to ignore them",
                missing
            )
        );
    }
}

}
