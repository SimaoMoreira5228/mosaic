#pragma once

#include <iosfwd>
#include <string>
#include <vector>

namespace mosaic::driver {

int c_contract_command(const std::vector<std::string>& arguments, std::ostream& output);

}
