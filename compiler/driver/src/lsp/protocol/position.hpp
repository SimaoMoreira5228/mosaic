#pragma once

#include <cstdint>

#include "source_map.hpp"
#include "span.hpp"

namespace mosaic::lsp {

struct Position {
    std::uint32_t line = 0;
    std::uint32_t character = 0;
};

struct Range {
    Position start;
    Position end;
};

[[nodiscard]] Position position_at(const base::SourceFile& file, std::uint32_t offset);

[[nodiscard]] Range range_of(const base::SourceFile& file, base::Span span);

[[nodiscard]] std::uint32_t offset_at(const base::SourceFile& file, Position position);

}
