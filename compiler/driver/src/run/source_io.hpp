#pragma once

#include <optional>
#include <string>

#include "source_map.hpp"

namespace mosaic::driver {

bool read_file(const std::string& path, std::string& contents);

std::optional<base::FileId> load_source(const std::string& path, base::SourceMap& sources);

}
