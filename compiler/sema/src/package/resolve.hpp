#pragma once

#include <span>
#include <vector>

#include "diagnostics.hpp"
#include "interner.hpp"
#include "package/package.hpp"
#include "resolve/resolution.hpp"
#include "source_map.hpp"

namespace mosaic::sema {

struct Resolved {
    Package package;
    std::vector<UnitResolution> units;
};

[[nodiscard]] Resolved resolve_package(
    std::span<const Unit> units,
    const base::SourceMap& sources,
    base::Interner& interner,
    base::Diagnostics& diagnostics
);

}
