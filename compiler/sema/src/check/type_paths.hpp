#pragma once

#include "diagnostics.hpp"
#include "interner.hpp"
#include "package/resolve.hpp"
#include "types/core/typed.hpp"
#include "types/lower/lower.hpp"

namespace mosaic::sema {

void check_type_path_bounds(
    const Resolved& resolved,
    const Typed& typed,
    const base::Interner& interner,
    base::Diagnostics& diagnostics,
    const TypeLowerer& lowerer
);

}
