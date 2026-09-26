#pragma once

#include "diagnostics.hpp"
#include "interner.hpp"
#include "package/package.hpp"
#include "types/core/typed.hpp"

namespace mosaic::sema {

void validate_borrow_signatures(
    const Package& package,
    const base::Interner& interner,
    base::Diagnostics& diagnostics,
    const Typed& typed
);

}
