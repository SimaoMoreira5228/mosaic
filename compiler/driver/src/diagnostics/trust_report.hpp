#pragma once

#include <ostream>

#include "interner.hpp"
#include "package/resolve.hpp"
#include "types/core/typed.hpp"

namespace mosaic::driver {

void report_trust(
    const sema::Resolved& resolved,
    const sema::Typed& typed,
    const base::Interner& interner,
    std::ostream& out
);

}
