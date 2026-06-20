#pragma once

#include "diagnostics.hpp"
#include "interner.hpp"
#include "package/package.hpp"
#include "types/adt/adt.hpp"

namespace mosaic::sema::repr {

void apply(
    AdtInfo* info,
    const Package& package,
    const base::Interner& interner,
    base::Diagnostics& diagnostics,
    const Def& def,
    bool is_enum
);

void validate_tag_range(
    const AdtInfo* info,
    const Package& package,
    base::Diagnostics& diagnostics,
    const Def& def
);

}
