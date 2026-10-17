#include <variant>

#include "lower/expr/adt.hpp"
#include "lower/lowerer.hpp"

namespace mosaic::mir {

namespace {

constexpr std::size_t max_destructure_depth = 256;

bool through_deref(const Body& body, const Place& place) {
    for (const Projection& projection : body.projections_of(place)) {
        if (projection.kind == ProjectionKind::Deref) {
            return true;
        }
    }
    return false;
}

}

bool FunctionLowerer::through_raw_deref(const Place& place) const {
    sema::TypeRef current = body_.locals[place.local.value].type;

    for (const Projection& projection : body_.projections_of(place)) {
        if (projection.kind == ProjectionKind::Deref && kind(current) == sema::TypeKind::Raw) {
            return true;
        }
        current = projection.type;
    }
    return false;
}

void FunctionLowerer::finish_pattern(front::PatternId id, const Place& place, sema::TypeRef type) {
    settle_pattern(id, place, type);
    register_pattern_locals(id, 0);
}

void FunctionLowerer::forget_consumed(const Place& place, sema::TypeRef type, base::Span span) {
    if (place.projections.empty() && live() && copy_.needs_release(type)) {
        emit_forget(place, type, span);
    }
}

void FunctionLowerer::settle_pattern(front::PatternId id, const Place& place, sema::TypeRef type) {
    if (ctx_.has_release_types && id.valid() && live() && !through_deref(body_, place)) {
        settle_destructure(id, place, type);
    }
}

void FunctionLowerer::settle_destructure(
    front::PatternId id,
    const Place& place,
    sema::TypeRef type
) {
    leftovers_.clear();
    bool moved = false;
    bool complete = true;
    collect_leftovers(id, place, type, moved, complete, 0);

    if (!moved || !complete) {
        return;
    }

    const base::Span span = ast_.patterns[id].span;
    for (const Place& leftover : leftovers_) {
        emit_release(leftover, place_type(leftover), span, {});
    }

    if (place.projections.empty()) {
        emit_forget(place, type, span);
    }
}

void FunctionLowerer::collect_leftovers(
    front::PatternId id,
    const Place& place,
    sema::TypeRef type,
    bool& moved,
    bool& complete,
    std::size_t depth
) {
    if (!id.valid() || depth >= max_destructure_depth) {
        return;
    }

    const front::Pattern& pattern = ast_.patterns[id];
    const bool destructures = std::holds_alternative<front::PathPattern>(pattern.data) ||
        std::holds_alternative<front::VariantPattern>(pattern.data) ||
        std::holds_alternative<front::StructPattern>(pattern.data);
    moved = moved || (destructures && copy_.is_linear(type));

    if (const auto* binding = std::get_if<front::BindingPattern>(&pattern.data)) {
        moved = moved || (binding->mode == front::BindingMode::Value && copy_.needs_release(type));
    } else if (std::holds_alternative<front::WildcardPattern>(pattern.data)) {
        if (copy_.needs_release(type)) {
            leftovers_.push_back(place);
        }
    } else if (const auto* variant = std::get_if<front::VariantPattern>(&pattern.data)) {
        collect_variant_leftovers(id, *variant, place, type, moved, complete, depth);
    } else if (const auto* record = std::get_if<front::StructPattern>(&pattern.data)) {
        collect_record_leftovers(id, *record, place, type, moved, complete, depth);
    } else if (std::holds_alternative<front::OrPattern>(pattern.data)) {
        complete = false;
    }
}

void FunctionLowerer::collect_variant_leftovers(
    front::PatternId id,
    const front::VariantPattern& pattern,
    const Place& place,
    sema::TypeRef type,
    bool& moved,
    bool& complete,
    std::size_t depth
) {
    const CtorTarget target = ctor_of(res_.patterns[id.value]);
    if (!target.is_ctor) {
        return;
    }

    const sema::AdtInfo* info = typed_.adts.find(target.variant.adt);
    if (info == nullptr) {
        return;
    }

    sema::TypeRef actual = type;
    const Place base = peeled(place, actual);
    const auto elements = ast_.pattern_lists[pattern.elements];
    const std::size_t count = payloads_of(typed_, *info, true, target.variant.index).size();

    for (std::uint32_t i = 0; i < count; ++i) {
        sema::TypeRef field_type;
        const Place field = variant_field(base, actual, target.variant, i, field_type);

        if (i < elements.size()) {
            collect_leftovers(elements[i], field, field_type, moved, complete, depth + 1);
        } else if (copy_.needs_release(field_type)) {
            leftovers_.push_back(field);
        }
    }
}

void FunctionLowerer::collect_record_leftovers(
    front::PatternId id,
    const front::StructPattern& pattern,
    const Place& place,
    sema::TypeRef type,
    bool& moved,
    bool& complete,
    std::size_t depth
) {
    const StructTarget target = struct_target(package_, typed_, res_.patterns[id.value]);
    const sema::AdtInfo* info = typed_.adts.find(target.adt);
    if (info == nullptr) {
        return;
    }

    sema::TypeRef actual = type;
    const Place base = peeled(place, actual);
    const auto payloads = payloads_of(typed_, *info, target.variant.valid(), target.variant.index);
    const auto fields = ast_.field_patterns[pattern.fields];

    for (std::uint32_t index = 0; index < payloads.size(); ++index) {
        sema::TypeRef field_type;
        const Place sub = target.variant.valid()
            ? variant_field(base, actual, target.variant, index, field_type)
            : struct_field(base, actual, index, field_type);

        bool listed = false;
        for (std::uint32_t i = 0; i < fields.size(); ++i) {
            if (field_index(payloads, fields[i].name) != index) {
                continue;
            }

            listed = true;
            if (fields[i].pattern.valid()) {
                collect_leftovers(fields[i].pattern, sub, field_type, moved, complete, depth + 1);
            } else {
                moved = moved || copy_.needs_release(field_type);
            }
        }

        if (!listed && copy_.needs_release(field_type)) {
            leftovers_.push_back(sub);
        }
    }
}

}
