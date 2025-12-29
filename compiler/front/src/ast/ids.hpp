#pragma once

#include <compare>
#include <cstdint>
#include <limits>

namespace mosaic::front {

template <typename Tag> struct Id {
    static constexpr std::uint32_t none = std::numeric_limits<std::uint32_t>::max();

    std::uint32_t value = none;

    [[nodiscard]] constexpr bool valid() const {
        return value != none;
    }

    auto operator<=>(const Id&) const = default;
};

template <typename T> struct List {
    std::uint32_t start = 0;
    std::uint32_t count = 0;

    [[nodiscard]] constexpr bool empty() const {
        return count == 0;
    }
};

struct ByteRange {
    std::uint32_t start = 0;
    std::uint32_t count = 0;
};

using ExprId = Id<struct ExprTag>;
using StmtId = Id<struct StmtTag>;
using TypeId = Id<struct TypeTag>;
using PatternId = Id<struct PatternTag>;
using ItemId = Id<struct ItemTag>;

}
