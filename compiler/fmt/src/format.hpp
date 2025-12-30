#pragma once

#include <cstdint>
#include <expected>
#include <string>
#include <string_view>

#include "diagnostics.hpp"
#include "source_map.hpp"

namespace mosaic::fmt {

enum class FormatError : std::uint8_t {
    ParseErrors,
    TokenStreamChanged,
    Internal,
};

[[nodiscard]] std::string_view format_error_message(FormatError error);

[[nodiscard]] std::expected<std::string, FormatError>
format_source(base::FileId file, std::string_view text, base::Diagnostics& diagnostics);

}
