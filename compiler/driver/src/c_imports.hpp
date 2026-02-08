#pragma once

#include "diagnostics.hpp"
#include "interner.hpp"
#include "source_map.hpp"
#include "span.hpp"
#include "std_imports.hpp"

namespace mosaic::driver {

void load_c_imports(
    SourceSet& set,
    base::SourceMap& sources,
    base::Interner& interner,
    base::Diagnostics& diagnostics
);

}
