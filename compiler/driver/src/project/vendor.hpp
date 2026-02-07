#pragma once

#include <filesystem>
#include <string>

namespace mosaic::driver {

bool vendor_project(const std::filesystem::path& start, std::string& error);

}
