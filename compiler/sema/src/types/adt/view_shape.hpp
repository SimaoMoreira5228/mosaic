#pragma once

#include <cstdint>

#include "types/core/typed.hpp"

namespace mosaic::sema {

enum class ViewShape : std::uint8_t {
    None,
    Single,
    Multiple,
};

[[nodiscard]] ViewShape view_shape(const Typed& typed, const TypeTable& types, TypeRef type);

}
