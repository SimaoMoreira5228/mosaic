#pragma once

#include <bit>
#include <cstdint>

#include "ast/ids.hpp"
#include "interner.hpp"

namespace mosaic::front {

enum class LiteralKind : std::uint8_t {
    Integer,
    Float,
    String,
    CString,
    Char,
    True,
    False,
    Null,
};

enum class LiteralSuffix : std::uint8_t {
    None,
    I8,
    I16,
    I32,
    I64,
    Isize,
    U8,
    U16,
    U32,
    U64,
    Usize,
    F32,
    F64,
};

struct Literal {
    LiteralKind kind = LiteralKind::Null;
    LiteralSuffix suffix = LiteralSuffix::None;
    base::Symbol text;
    std::uint32_t low = 0;
    std::uint32_t high = 0;

    void set_bits(std::uint64_t bits) {
        low = static_cast<std::uint32_t>(bits);
        high = static_cast<std::uint32_t>(bits >> 32);
    }

    [[nodiscard]] std::uint64_t bits() const {
        return static_cast<std::uint64_t>(low) | (static_cast<std::uint64_t>(high) << 32);
    }

    [[nodiscard]] std::uint64_t integer() const {
        return bits();
    }

    [[nodiscard]] double real() const {
        return std::bit_cast<double>(bits());
    }

    [[nodiscard]] std::uint32_t scalar() const {
        return low;
    }

    [[nodiscard]] ByteRange bytes() const {
        return ByteRange{.start = low, .count = high};
    }
};

[[nodiscard]] constexpr bool is_float_suffix(LiteralSuffix suffix) {
    return suffix == LiteralSuffix::F32 || suffix == LiteralSuffix::F64;
}

}
