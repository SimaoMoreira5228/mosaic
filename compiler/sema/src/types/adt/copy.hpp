#pragma once

#include "diagnostics.hpp"
#include "interner.hpp"
#include "package/resolve.hpp"
#include "types/core/typed.hpp"

namespace mosaic::sema {

void validate_copy_types(
    const Resolved& resolved,
    const base::Interner& interner,
    base::Diagnostics& diagnostics,
    const Typed& typed
);

}
