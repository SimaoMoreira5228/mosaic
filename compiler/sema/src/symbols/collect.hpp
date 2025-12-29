#pragma once

#include "diagnostics.hpp"
#include "interner.hpp"

namespace mosaic::sema {

class Package;

void collect_symbols(
    Package& package,
    const base::Interner& interner,
    base::Diagnostics& diagnostics
);

void attach_extensions(
    Package& package,
    const base::Interner& interner,
    base::Diagnostics& diagnostics
);

}
