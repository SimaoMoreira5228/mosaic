#pragma once

#include <cstddef>
#include <string>

namespace mosaic::front {

inline constexpr std::size_t min_tuple_arity = 2;
inline constexpr std::size_t max_tuple_arity = 8;

[[nodiscard]] inline std::string tuple_type_name(std::size_t arity) {
    return "(" + std::string(arity - 1, ',') + ")";
}

[[nodiscard]] inline std::string tuple_field_name(std::size_t index) {
    return std::to_string(index);
}

}
