#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace mosaic::front {

inline constexpr std::uint32_t replacement_scalar = 0xFFFD;

void append_utf8(std::string& out, std::uint32_t scalar);

void decode_string(std::string_view text, std::string& out);

[[nodiscard]] std::uint32_t decode_char(std::string_view text);

}
