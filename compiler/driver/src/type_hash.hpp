#pragma once

#include <span>
#include <string>
#include <vector>

namespace mosaic::driver {

struct Compilation;

struct TypeLayoutHash {
    std::string module;
    std::string type;
    std::string hash;
    bool reloadable = false;
};

[[nodiscard]] std::vector<TypeLayoutHash> layout_hashes(const Compilation& compilation);

[[nodiscard]] std::vector<std::string>
changed_layouts(std::span<const TypeLayoutHash> before, std::span<const TypeLayoutHash> after);

}
