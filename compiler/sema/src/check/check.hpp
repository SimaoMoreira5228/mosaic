#pragma once

#include "diagnostics.hpp"
#include "interner.hpp"
#include "package/resolve.hpp"
#include "types/core/typed.hpp"

namespace mosaic::sema {

[[nodiscard]] Typed check_package(
    const Resolved& resolved,
    const base::Interner& interner,
    base::Diagnostics& diagnostics,
    int jobs = 1,
    bool aggregate_abi_conformant = true
);

}
