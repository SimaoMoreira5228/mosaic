#pragma once

#include <cstddef>
#include <filesystem>
#include <optional>
#include <span>
#include <string>

#include "sha256.hpp"

namespace mosaic::driver {

using base::Sha256;
using base::sha256_hex;

std::optional<std::string>
hash_directory(const std::filesystem::path& directory, std::string& error);

}
