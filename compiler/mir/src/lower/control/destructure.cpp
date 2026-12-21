#include <variant>
#include <vector>

#include "lower/expr/adt.hpp"
#include "lower/lowerer.hpp"
#include "types/adt/variant.hpp"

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

bool FunctionLowerer::irrefutable_pattern(front::PatternId id, std::size_t depth) const {
    if (!id.valid()) {
        return true;
    }
    if (depth >= max_destructure_depth) {
        return false;
    }

    const front::Pattern& pattern = ast_.patterns[id];
    if (std::holds_alternative<front::WildcardPattern>(pattern.data)) {
        return true;
    }
    if (std::holds_alternative<front::BindingPattern>(pattern.data)) {
        return res_.patterns[id.value].kind == sema::ResKind::Local;
    }
    if (const auto* record = std::get_if<front::StructPattern>(&pattern.data)) {
        const StructTarget target = struct_target(package_, typed_, res_.patterns[id.value]);
        if (target.variant.valid()) {
            return false;
        }

        const auto fields = ast_.field_patterns[record->fields];
        for (std::uint32_t i = 0; i < fields.size(); ++i) {
            if (fields[i].pattern.valid()) {
                if (!irrefutable_pattern(fields[i].pattern, depth + 1)) {
                    return false;
                }
                continue;
            }
            if (res_.field_patterns[record->fields.start + i].kind != sema::ResKind::Local) {
                return false;
            }
        }
        return true;
    }
    return false;
}

void FunctionLowerer::release_failed_linear_pattern(
    front::PatternId id,
    const Place& place,
    sema::TypeRef type,
    base::Span span
) {
    if (!live() || !id.valid() || !place.projections.empty() || !copy_.is_linear(type)) {
        return;
    }

    const sema::AdtInfo* info = adt_info_of(typed_, body_.types, type);
    if (info == nullptr || !info->is_enum || info->count <= 1) {
        return;
    }

    const front::Pattern& pattern = ast_.patterns[id];
    const sema::Resolution& resolution = res_.patterns[id.value];
    CtorTarget target;
    if (const auto* variant = std::get_if<front::VariantPattern>(&pattern.data)) {
        target = ctor_of(resolution);
        const auto elements = ast_.pattern_lists[variant->elements];
        for (const front::PatternId element : elements) {
            if (!irrefutable_pattern(element, 0)) {
                return;
            }
        }
    } else if (const auto* record = std::get_if<front::StructPattern>(&pattern.data)) {
        const StructTarget found = struct_target(package_, typed_, resolution);
        target = CtorTarget{.variant = found.variant, .is_ctor = found.variant.valid()};
        const auto fields = ast_.field_patterns[record->fields];
        for (std::uint32_t i = 0; i < fields.size(); ++i) {
            if (fields[i].pattern.valid()) {
                if (!irrefutable_pattern(fields[i].pattern, 0)) {
                    return;
                }
                continue;
            }
            if (res_.field_patterns[record->fields.start + i].kind != sema::ResKind::Local) {
                return;
            }
        }
    } else if (
        std::holds_alternative<front::PathPattern>(pattern.data) ||
        std::holds_alternative<front::BindingPattern>(pattern.data)
    ) {
        target = ctor_of(resolution);
    } else {
        return;
    }

    if (!target.is_ctor || target.variant.adt != body_.types.adt_def(type) ||
        target.variant.index >= info->count) {
        return;
    }

    const auto variants = typed_.adts.variants_of(*info);
    std::vector<std::uint32_t> remaining;
    remaining.reserve(info->count - 1);
    for (std::uint32_t index = 0; index < info->count; ++index) {
        if (index == target.variant.index) {
            continue;
        }

        for (const sema::Payload& payload : typed_.adts.payload(variants[index])) {
            const sema::TypeRef field_type =
                instantiate_payload(body_.types, *info, type, payload.type);
            if (copy_.is_linear(field_type)) {
                return;
            }
        }
        remaining.push_back(index);
    }

    const sema::TypeRef isize = primitive(sema::TypeKind::Isize);
    const LocalId discriminant = new_temp(isize);
    builder_.emit(
        span,
        Assign{.dest = builder_.place(discriminant), .value = Discriminant{.place = place}}
    );

    const BlockId join = builder_.new_block();
    std::vector<BlockId> blocks;
    std::vector<SwitchCase> arms;
    blocks.reserve(remaining.size());
    arms.reserve(remaining.size());
    for (const std::uint32_t index : remaining) {
        const BlockId block = builder_.new_block();
        blocks.push_back(block);
        arms.push_back(SwitchCase{.value = index, .target = block});
    }

    builder_.terminate(
        span,
        Switch{
            .discriminant = operand_of(builder_.place(discriminant), isize),
            .cases = body_.cases.add(arms),
            .otherwise = builder_.unreachable_block(),
        }
    );

    const sema::DefId adt = body_.types.adt_def(type);
    for (std::size_t k = 0; k < remaining.size(); ++k) {
        if (!builder_.enter(blocks[k])) {
            continue;
        }

        const sema::VariantRef variant{.adt = adt, .index = remaining[k]};
        const std::uint32_t fields =
            static_cast<std::uint32_t>(typed_.adts.payload(variants[remaining[k]]).size());
        for (std::uint32_t field = 0; field < fields; ++field) {
            sema::TypeRef field_type;
            const Place payload = variant_field(place, type, variant, field, field_type);
            if (copy_.needs_release(field_type)) {
                emit_release(payload, field_type, span, {});
            }
        }

        emit_forget(place, type, span);
        builder_.terminate(span, Goto{.target = join});
    }

    static_cast<void>(builder_.enter(join));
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
    collect_leftovers(id, place, type, moved, complete, 0, front::BindingMode::Value);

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
    std::size_t depth,
    front::BindingMode default_mode
) {
    if (!id.valid() || depth >= max_destructure_depth) {
        return;
    }

    const front::BindingMode mode = pattern_mode(default_mode, type);
    if (mode != front::BindingMode::Value) {
        return;
    }

    const front::Pattern& pattern = ast_.patterns[id];
    const bool destructures = std::holds_alternative<front::PathPattern>(pattern.data) ||
        std::holds_alternative<front::VariantPattern>(pattern.data) ||
        std::holds_alternative<front::StructPattern>(pattern.data);
    moved = moved || (destructures && copy_.needs_release(type));

    if (const auto* binding = std::get_if<front::BindingPattern>(&pattern.data)) {
        const front::BindingMode effective =
            binding->mode == front::BindingMode::Value ? default_mode : binding->mode;
        moved = moved || (effective == front::BindingMode::Value && copy_.needs_release(type));
    } else if (std::holds_alternative<front::WildcardPattern>(pattern.data)) {
        if (copy_.needs_release(type)) {
            leftovers_.push_back(place);
        }
    } else if (const auto* variant = std::get_if<front::VariantPattern>(&pattern.data)) {
        collect_variant_leftovers(id, *variant, place, type, moved, complete, depth, default_mode);
    } else if (const auto* record = std::get_if<front::StructPattern>(&pattern.data)) {
        collect_record_leftovers(id, *record, place, type, moved, complete, depth, default_mode);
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
    std::size_t depth,
    front::BindingMode default_mode
) {
    const CtorTarget target = ctor_of(res_.patterns[id.value]);
    if (!target.is_ctor) {
        return;
    }

    const sema::AdtInfo* info = typed_.adts.find(target.variant.adt);
    if (info == nullptr) {
        return;
    }

    const front::BindingMode inner_mode = pattern_mode(default_mode, type);
    sema::TypeRef actual = type;
    const Place base = peeled(place, actual);
    const auto elements = ast_.pattern_lists[pattern.elements];
    const std::size_t count = payloads_of(typed_, *info, true, target.variant.index).size();

    for (std::uint32_t i = 0; i < count; ++i) {
        sema::TypeRef field_type;
        const Place field = variant_field(base, actual, target.variant, i, field_type);

        if (i < elements.size()) {
            collect_leftovers(
                elements[i],
                field,
                field_type,
                moved,
                complete,
                depth + 1,
                inner_mode
            );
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
    std::size_t depth,
    front::BindingMode default_mode
) {
    const StructTarget target = struct_target(package_, typed_, res_.patterns[id.value]);
    const sema::AdtInfo* info = typed_.adts.find(target.adt);
    if (info == nullptr) {
        return;
    }

    const front::BindingMode inner_mode = pattern_mode(default_mode, type);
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
                collect_leftovers(
                    fields[i].pattern,
                    sub,
                    field_type,
                    moved,
                    complete,
                    depth + 1,
                    inner_mode
                );
            } else {
                moved = moved ||
                    (inner_mode == front::BindingMode::Value && copy_.needs_release(field_type));
            }
        }

        if (!listed && copy_.needs_release(field_type)) {
            leftovers_.push_back(sub);
        }
    }
}

}
