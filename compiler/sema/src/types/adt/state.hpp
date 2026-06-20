#pragma once

#include "def/def.hpp"
#include "diagnostics.hpp"
#include "interner.hpp"
#include "package/package.hpp"
#include "types/adt/adt.hpp"

namespace mosaic::sema {

void apply_state_attributes(
    const Package& package,
    const base::Interner& interner,
    base::Diagnostics& diagnostics,
    const Def& def,
    AdtInfo* info,
    bool is_enum
);

void validate_state_structs(
    const Package& package,
    base::Diagnostics& diagnostics,
    const AdtTable& adts
);

}
