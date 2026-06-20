#pragma once

#include <cstdint>

#include "ir/mir_ids.hpp"
#include "types/core/type.hpp"

namespace mosaic::mir {

enum class ProjectionKind : std::uint8_t {
    Field,
    Deref,
    Index,
    Downcast,
};

struct Projection {
    ProjectionKind kind = ProjectionKind::Field;
    bool checked = false;
    std::uint32_t value = 0;
    sema::TypeRef type;
};

struct Place {
    LocalId local;
    List<Projection> projections;
};

}
