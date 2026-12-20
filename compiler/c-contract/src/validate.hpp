#pragma once

#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

#include "contract.hpp"

namespace mosaic::c_contract {

std::optional<std::string> check_role_shape(const ArgFact& fact, bool result);

void validate_contract(
    const Contract& contract,
    std::string_view file,
    std::vector<Diagnostic>& diagnostics
);

}
