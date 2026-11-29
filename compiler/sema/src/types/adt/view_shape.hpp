#pragma once

#include <cstdint>

#include "types/core/typed.hpp"

namespace mosaic::sema {

class TypeLowerer;

enum class ViewShape : std::uint8_t {
    None,
    Single,
    Multiple,
};

[[nodiscard]] ViewShape view_shape(const Typed& typed, const TypeTable& types, TypeRef type);

void mark_generic_view_bounds(const Package& package, const TypeLowerer& lowerer, Typed& typed);

[[nodiscard]] bool
view_contains_reference(const Typed& typed, const TypeTable& types, TypeRef type);

}
