#pragma once

#include <string>
#include <string_view>
#include <vector>

#include "c/import/std_imports.hpp"
#include "diagnostics.hpp"
#include "interner.hpp"
#include "source_map.hpp"
#include "span.hpp"

namespace mosaic::driver {

std::string resolve_c_header(std::string_view header, const std::vector<std::string>& include_dirs);

void load_c_imports(
    SourceSet& set,
    base::SourceMap& sources,
    base::Interner& interner,
    base::Diagnostics& diagnostics
);

}
