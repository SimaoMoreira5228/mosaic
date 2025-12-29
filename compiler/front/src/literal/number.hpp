#pragma once

#include <cstdint>
#include <string_view>

#include "ast/literal.hpp"

namespace mosaic::front {

enum class NumberError : std::uint8_t {
    None,
    Overflow,
    OutOfRange,
};

struct DecodedInteger {
    std::uint64_t value = 0;
    LiteralSuffix suffix = LiteralSuffix::None;
    NumberError error = NumberError::None;
};

struct DecodedFloat {
    double value = 0.0;
    LiteralSuffix suffix = LiteralSuffix::None;
    NumberError error = NumberError::None;
};

[[nodiscard]] DecodedInteger decode_integer(std::string_view text);

[[nodiscard]] DecodedFloat decode_float(std::string_view text);

}
