#pragma once

#include "def/def.hpp"
#include "diagnostics.hpp"
#include "interner.hpp"
#include "package/package.hpp"
#include "types/adt/adt.hpp"

namespace mosaic::sema {

void apply_arena_attribute(
    const Package& package,
    const base::Interner& interner,
    base::Diagnostics& diagnostics,
    const Def& def,
    AdtInfo* info
);

}
