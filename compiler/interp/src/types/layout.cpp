#include "types/layout.hpp"

#include <algorithm>
#include <array>

namespace mosaic::interp {

namespace {

constexpr std::uint32_t pointer_size = 8;
constexpr std::uint32_t fat_size = 16;
constexpr std::uint64_t max_size = std::numeric_limits<std::int32_t>::max();

std::uint32_t align_up(std::uint32_t value, std::uint32_t align) {
    return (value + align - 1) / align * align;
}

Layout scalar(std::uint32_t size, std::uint32_t align) {
    return Layout{.size = size, .align = align, .state = LayoutState::Done};
}

Layout bad_layout() {
    return Layout{.state = LayoutState::Bad};
}

}

Layout Layouts::of(RType type) {
    if (!type.valid()) {
        return bad_layout();
    }

    if (type.value >= cache_.size()) {
        cache_.resize(types_.size());
    }

    const Layout cached = cache_[type.value];
    if (cached.state == LayoutState::Done || cached.state == LayoutState::Bad) {
        return cached;
    }
    if (cached.state == LayoutState::Busy) {
        return bad_layout();
    }

    cache_[type.value].state = LayoutState::Busy;
    compute(type);
    return cache_[type.value];
}

Field Layouts::field(const Layout& layout, std::uint32_t variant, std::uint32_t index) const {
    const Shape shape = shapes_[layout.shape + variant];
    return fields_[shape.first + index];
}

std::uint32_t Layouts::field_count(const Layout& layout, std::uint32_t variant) const {
    return shapes_[layout.shape + variant].count;
}

void Layouts::compute(RType type) {
    const RNode node = types_.node(type);
    Layout layout = bad_layout();

    switch (node.kind) {
    case sema::TypeKind::Void:
    case sema::TypeKind::Never:
        layout = scalar(0, 1);
        break;
    case sema::TypeKind::Bool:
        layout = scalar(1, 1);
        break;
    case sema::TypeKind::Char:
    case sema::TypeKind::F32:
    case sema::TypeKind::CFloat:
        layout = scalar(4, 4);
        break;
    case sema::TypeKind::F64:
    case sema::TypeKind::CDouble:
        layout = scalar(8, 8);
        break;
    case sema::TypeKind::Ref:
    case sema::TypeKind::RefMut:
    case sema::TypeKind::Raw:
    case sema::TypeKind::Fn:
    case sema::TypeKind::FnOnce:
        layout = scalar(pointer_size, pointer_size);
        break;
    case sema::TypeKind::Slice:
    case sema::TypeKind::SliceMut:
    case sema::TypeKind::String:
    case sema::TypeKind::StringView:
    case sema::TypeKind::CStringView:
    case sema::TypeKind::ByteView:
        layout = scalar(fat_size, pointer_size);
        break;
    case sema::TypeKind::Array: {
        const Layout element = of(types_.inner(type));
        const std::uint64_t total = element.size * types_.array_length(type);
        if (element.ok() && total <= max_size) {
            layout = scalar(static_cast<std::uint32_t>(total), element.align);
        }
        break;
    }
    case sema::TypeKind::Adt:
        compute_adt(type, layout);
        break;
    case sema::TypeKind::Closure:
        compute_closure(type, layout);
        break;
    default:
        if (sema::is_integer(node.kind)) {
            const std::uint32_t bytes = sema::integer_bits(node.kind) / 8;
            layout = scalar(bytes, bytes);
        }
        break;
    }

    cache_[type.value] = layout;
}

bool Layouts::place_fields(
    std::span<const RType> types,
    std::uint32_t start,
    Layout& layout,
    std::vector<Field>& out
) {
    std::uint32_t cursor = start;

    for (const RType type : types) {
        const Layout part = of(type);
        if (!part.ok()) {
            return false;
        }

        cursor = align_up(cursor, part.align);
        out.push_back(Field{.offset = cursor, .type = type});
        cursor += part.size;
        layout.align = std::max(layout.align, part.align);
    }

    layout.size = std::max(layout.size, cursor);
    return true;
}

bool Layouts::place_packed_fields(
    std::span<const RType> types,
    Layout& layout,
    std::vector<Field>& out
) {
    std::uint32_t cursor = 0;

    for (const RType type : types) {
        const Layout part = of(type);
        if (!part.ok()) {
            return false;
        }

        out.push_back(Field{.offset = cursor, .type = type});
        cursor += part.size;
    }

    layout.size = cursor;
    return true;
}

bool Layouts::place_union_fields(
    std::span<const RType> types,
    Layout& layout,
    std::vector<Field>& out
) {
    for (const RType type : types) {
        const Layout part = of(type);
        if (!part.ok()) {
            return false;
        }

        out.push_back(Field{.offset = 0, .type = type});
        layout.size = std::max(layout.size, part.size);
        layout.align = std::max(layout.align, part.align);
    }

    return true;
}

void Layouts::compute_adt(RType type, Layout& layout) {
    const RNode node = types_.node(type);
    const sema::AdtInfo* info = typed_.adts.find(sema::DefId{node.a});
    const std::span<const std::uint32_t> args = types_.words(type);
    if (info == nullptr || args.size() < info->param_count) {
        return;
    }

    std::vector<SubstEntry> entries;
    entries.reserve(info->param_count);
    for (std::uint32_t i = 0; i < info->param_count; ++i) {
        entries.push_back(
            SubstEntry{.unit = info->unit, .index = info->param_base + i, .type = RType{args[i]}}
        );
    }

    const auto payload_types = [&](std::span<const sema::Payload> payloads,
                                   std::vector<RType>& out) {
        for (const sema::Payload& payload : payloads) {
            const RType converted = types_.convert(typed_.types, payload.type, entries);
            if (!converted.valid()) {
                return false;
            }
            out.push_back(converted);
        }
        return true;
    };

    Layout built = scalar(0, 1);
    std::vector<std::vector<Field>> groups;

    if (!info->is_enum) {
        std::vector<RType> types;
        groups.emplace_back();
        if (!payload_types(typed_.adts.fields(*info), types)) {
            return;
        }
        if (info->is_union) {
            built.is_union = true;
            if (!place_union_fields(types, built, groups.back())) {
                return;
            }
        } else if (
            info->packed ? !place_packed_fields(types, built, groups.back())
                         : !place_fields(types, 0, built, groups.back())
        ) {
            return;
        }
    } else {
        const std::uint32_t tag_bytes = sema::integer_bits(info->tag) / 8;
        built = scalar(tag_bytes, tag_bytes);
        built.tag_size = tag_bytes;
        built.tag = info->tag;
        built.is_enum = true;

        std::vector<std::vector<RType>> variant_types;
        std::uint32_t payload_align = 1;
        for (const sema::VariantInfo& variant : typed_.adts.variants_of(*info)) {
            variant_types.emplace_back();
            if (!payload_types(typed_.adts.payload(variant), variant_types.back())) {
                return;
            }

            for (const RType field_type : variant_types.back()) {
                const Layout part = of(field_type);
                if (!part.ok()) {
                    return;
                }
                payload_align = std::max(payload_align, part.align);
            }
        }

        const std::uint32_t payload_start = align_up(tag_bytes, payload_align);
        for (const std::vector<RType>& types : variant_types) {
            groups.emplace_back();
            if (!place_fields(types, payload_start, built, groups.back())) {
                return;
            }
        }
    }

    if (info->align != 0) {
        built.align = std::max(built.align, info->align);
    }

    if (built.size == 0) {
        built.size = 1;
    }

    commit(built, groups);
    built.size = align_up(built.size, built.align);
    layout = built;
}

void Layouts::compute_closure(RType type, Layout& layout) {
    const RNode node = types_.node(type);
    const sema::ClosureInfo& info = typed_.closures.info(node.a);
    const std::vector<SubstEntry> entries = types_.closure_subst(type);

    std::vector<RType> types;
    for (const sema::Capture& capture : typed_.closures.captures_of(info)) {
        RType held = types_.convert(typed_.types, capture.type, entries);
        if (!held.valid()) {
            return;
        }

        if (!info.is_move) {
            const sema::TypeKind kind =
                capture.mutated ? sema::TypeKind::RefMut : sema::TypeKind::Ref;
            held = types_.make(kind, held.value, {});
        }
        types.push_back(held);
    }

    Layout built = scalar(0, 1);
    std::vector<std::vector<Field>> groups;
    groups.emplace_back();
    if (!place_fields(types, 0, built, groups.back())) {
        return;
    }

    commit(built, groups);
    built.size = align_up(built.size, built.align);
    layout = built;
}

void Layouts::commit(Layout& layout, const std::vector<std::vector<Field>>& groups) {
    layout.shape = static_cast<std::uint32_t>(shapes_.size());
    layout.variants = static_cast<std::uint32_t>(groups.size());

    for (const std::vector<Field>& group : groups) {
        shapes_.push_back(
            Shape{
                .first = static_cast<std::uint32_t>(fields_.size()),
                .count = static_cast<std::uint32_t>(group.size()),
            }
        );
        fields_.insert(fields_.end(), group.begin(), group.end());
    }
}

}
