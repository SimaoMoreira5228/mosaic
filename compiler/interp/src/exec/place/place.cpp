#include "exec/machine.hpp"

namespace mosaic::interp {

Loc Machine::local_loc(mir::LocalId local) {
    const LocalSlot& slot = plans_.local(plan(), local.value);
    return Loc{.address = base_ + slot.offset, .type = slot.type, .ok = true};
}

Loc Machine::place_loc(const mir::Place& place) {
    Loc loc = local_loc(place.local);
    std::uint32_t variant = 0;

    for (const mir::Projection& projection : body_->projections_of(place)) {
        loc = project(loc, projection, variant);
        if (!loc.ok) {
            return loc;
        }
    }
    return loc;
}

Loc Machine::project(Loc loc, const mir::Projection& projection, std::uint32_t& variant) {
    switch (projection.kind) {
    case mir::ProjectionKind::Downcast:
        variant = projection.value;
        return loc;
    case mir::ProjectionKind::Field: {
        const Layout layout = layouts_.of(loc.type);
        const std::uint32_t chosen = layout.is_enum ? variant : 0;
        variant = 0;

        const bool known = layout.ok() && chosen < layout.variants;
        if (!known || projection.value >= layouts_.field_count(layout, chosen)) {
            fault("E-INTERP-PROJECTION", "field projection does not match the value layout");
            return Loc{};
        }

        const Field field = layouts_.field(layout, chosen, projection.value);
        return Loc{.address = loc.address + field.offset, .type = field.type, .ok = true};
    }
    case mir::ProjectionKind::Deref: {
        const sema::TypeKind kind = types_.kind(loc.type);
        if (kind != sema::TypeKind::Ref && kind != sema::TypeKind::RefMut &&
            kind != sema::TypeKind::Raw) {
            fault("E-INTERP-PROJECTION", "dereference of a value that is not a pointer");
            return Loc{};
        }

        const auto pointer = memory_.load<std::uint64_t>(loc.address);
        if (pointer == 0) {
            raise_named("null_deref", "dereference of a null pointer");
            return Loc{};
        }
        return Loc{.address = pointer, .type = types_.inner(loc.type), .ok = true};
    }
    case mir::ProjectionKind::Index: {
        const sema::TypeKind kind = types_.kind(loc.type);
        const Loc position = local_loc(mir::LocalId{projection.value});
        const std::uint64_t index = load_scalar(position);

        std::uint64_t start = loc.address;
        std::uint64_t length = 0;
        RType element;

        if (kind == sema::TypeKind::Array) {
            length = types_.array_length(loc.type);
            element = types_.inner(loc.type);
        } else if (is_sequence(kind)) {
            start = memory_.load<std::uint64_t>(loc.address);
            length = memory_.load<std::uint64_t>(loc.address + 8);
            element = kind == sema::TypeKind::Slice || kind == sema::TypeKind::SliceMut
                ? types_.inner(loc.type)
                : types_.primitive(sema::TypeKind::U8);
        } else {
            fault("E-INTERP-PROJECTION", "indexing a value that is not an array or slice");
            return Loc{};
        }

        if (index >= length) {
            raise(mir::TrapKind::BoundsCheck);
            return Loc{};
        }

        const std::uint64_t stride = layouts_.size_of(element);
        return Loc{.address = start + (index * stride), .type = element, .ok = true};
    }
    }
    return Loc{};
}

void Machine::mark_assigned(const mir::Place& place) {
    if (place.projections.empty()) {
        states_[states_base_ + place.local.value] = LocalState::Init;
    }
}

bool Machine::is_sequence(sema::TypeKind kind) const {
    return kind == sema::TypeKind::Slice || kind == sema::TypeKind::SliceMut ||
        kind == sema::TypeKind::String || kind == sema::TypeKind::StringView ||
        kind == sema::TypeKind::CStringView || kind == sema::TypeKind::ByteView;
}

}
