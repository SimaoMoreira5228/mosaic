#pragma once

#include "diagnostics.hpp"
#include "interner.hpp"
#include "package/resolve.hpp"
#include "types/core/typed.hpp"
#include "types/lower/lower.hpp"

namespace mosaic::sema {

void collect_types(
    const Resolved& resolved,
    const base::Interner& interner,
    base::Diagnostics& diagnostics,
    Typed& typed,
    bool aggregate_abi_conformant = true
);

}
