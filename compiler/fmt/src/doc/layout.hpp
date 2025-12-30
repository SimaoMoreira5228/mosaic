#pragma once

#include <cstdint>
#include <string>

#include "doc/doc.hpp"

namespace mosaic::fmt {

inline constexpr std::uint32_t line_width = 100;
inline constexpr std::uint32_t indent_width = 4;

[[nodiscard]] std::string layout(const DocArena& arena, DocId root);

}
