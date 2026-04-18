#pragma once

#include <cstdint>
#include <string_view>

#include "text/buffer.hpp"

namespace mosaic::cgen {

[[nodiscard]] std::string_view runtime_prelude();

[[nodiscard]] std::string_view runtime_core();

[[nodiscard]] std::string_view runtime_decls();

[[nodiscard]] std::string_view runtime_print();

[[nodiscard]] std::string_view runtime_print_decls();

void runtime_numeric(Buffer& out, std::uint32_t mask);

void runtime_numeric_decls(Buffer& out, std::uint32_t mask);

}
