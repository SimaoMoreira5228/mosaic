#pragma once

#include <iosfwd>
#include <string>
#include <vector>

namespace mosaic::driver {

int msvc_sdk_command(const std::vector<std::string>& arguments, std::ostream& output);

}
