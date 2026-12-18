#pragma once

#include <cstdint>
#include <vector>

#include "audit.hpp"

namespace mosaic::audit {

bool parse_elf_file(const std::vector<std::uint8_t>& bytes, BinaryInfo& info);
bool parse_macho_file(const std::vector<std::uint8_t>& bytes, BinaryInfo& info);
bool parse_pe_file(const std::vector<std::uint8_t>& bytes, BinaryInfo& info);

}
