#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

#include "target.hpp"

namespace mosaic::driver {

[[nodiscard]] std::filesystem::path toolchain_sysroot_root();
[[nodiscard]] std::optional<std::filesystem::path> user_cache_root();
[[nodiscard]] std::optional<std::filesystem::path> bundled_sysroot(const base::Target& target);
[[nodiscard]] std::string
resolve_sysroot(std::string_view target, std::string_view explicit_sysroot);

}
