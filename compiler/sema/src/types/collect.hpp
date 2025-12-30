#pragma once

#include "diagnostics.hpp"
#include "interner.hpp"
#include "package/resolve.hpp"
#include "types/lower.hpp"
#include "types/typed.hpp"

namespace mosaic::sema {

void collect_types(
    const Resolved& resolved,
    const base::Interner& interner,
    base::Diagnostics& diagnostics,
    Typed& typed
);

}
