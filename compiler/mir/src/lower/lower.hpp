#pragma once

#include <string_view>

#include "diagnostics.hpp"
#include "interner.hpp"
#include "ir/body.hpp"
#include "package/resolve.hpp"
#include "source_map.hpp"
#include "types/core/typed.hpp"

namespace mosaic::mir {

[[nodiscard]] Mir lower_package(
    const sema::Resolved& resolved,
    const sema::Typed& typed,
    base::Interner& interner,
    base::Diagnostics& diagnostics,
    const base::SourceMap& sources,
    std::string_view target = {}
);

}
