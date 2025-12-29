#pragma once

#include <compare>
#include <cstdint>

namespace mosaic::base {

struct FileId {
    std::uint32_t value = 0;

    auto operator<=>(const FileId&) const = default;
};

struct Span {
    std::uint32_t start = 0;
    std::uint32_t end = 0;

    [[nodiscard]] constexpr std::uint32_t length() const {
        return end - start;
    }

    [[nodiscard]] constexpr bool empty() const {
        return start == end;
    }

    auto operator<=>(const Span&) const = default;
};

}
