#pragma once

#include <filesystem>
#include <iosfwd>
#include <string>

namespace mosaic::driver {

bool print_tree(const std::filesystem::path& start, std::ostream& out, std::string& error);

}
