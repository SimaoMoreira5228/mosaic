#pragma once

#include <cstddef>
#include <string_view>

namespace mosaic::base {

[[nodiscard]] bool is_valid_utf8(std::string_view text);

[[nodiscard]] std::size_t utf8_sequence_length(unsigned char lead);

}
