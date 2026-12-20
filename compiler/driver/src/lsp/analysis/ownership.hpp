#pragma once

#include <cstdint>
#include <optional>

#include "check.hpp"
#include "lsp/analysis/semantic.hpp"
#include "run/pipeline.hpp"

namespace mosaic::lsp {

[[nodiscard]] std::optional<own::OwnershipState> ownership_state_at(
    driver::Compilation& compilation,
    const UnitContext& context,
    std::uint32_t local_index,
    std::uint32_t offset
);

}
