#pragma once

#include <cstdint>
#include <string>
#include <unordered_map>

#include "translation.hpp"

namespace clang {

class MacroInfo;
class Preprocessor;

}

namespace mosaic::c_import {

bool evaluate_constant(
    const clang::MacroInfo* info,
    const clang::Preprocessor& preprocessor,
    const std::unordered_map<std::string, std::uint64_t>& known,
    const std::unordered_map<std::string, ConstantType>& types,
    std::uint64_t& value,
    ConstantType& type
);

}
