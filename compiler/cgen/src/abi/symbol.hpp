#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace mosaic::cgen {

struct DemangledSymbol {
    std::string module;
    std::string name;
    std::optional<std::string> signature_hash;
    std::optional<std::string> substitution_hash;
};

std::string mangle_function_symbol(
    std::string_view module_path,
    std::string_view name,
    std::uint64_t signature_hash,
    std::uint64_t substitution_hash
);

std::optional<DemangledSymbol> demangle_symbol(std::string_view symbol);

}
