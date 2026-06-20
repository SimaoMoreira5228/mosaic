#pragma once

#include <string>
#include <string_view>

#include "diagnostics.hpp"
#include "source_map.hpp"

namespace mosaic::driver {

// Appends `text` to `out` as a quoted, escaped JSON string.
void append_json_string(std::string& out, std::string_view text);

[[nodiscard]] std::string
diagnostics_json(const base::Diagnostics& diagnostics, const base::SourceMap& sources);

}
